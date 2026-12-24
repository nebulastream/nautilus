//! The attribute macro of `nautilus-jit`, which re-exports it with the feature `macros`.
use proc_macro::TokenStream;
use proc_macro2::{Span, TokenStream as Tokens};
use quote::{quote, quote_spanned, ToTokens};
use std::collections::HashSet;
use std::mem;
use syn::spanned::Spanned;
use syn::visit::{self, Visit};
use syn::visit_mut::{self, VisitMut};
use syn::*;

/// Lets a staged function be written like an ordinary one.
///
/// ```ignore
/// #[nautilus_jit::function]
/// fn sum_above(values: &[i64], limit: i64) -> i64 {
///     let mut sum = 0;
///     for value in values {
///         if value > limit {
///             sum += value;
///         }
///     }
///     sum
/// }
/// # let engine = nautilus_jit::Engine::new().unwrap();
/// let compiled = engine.compile_fn(sum_above).unwrap();
/// assert_eq!(compiled.call(&[1, 5, 9], 4).unwrap(), 14);
/// ```
///
/// It is syntax and nothing else. The function becomes one that takes and returns `Val`s, and the constructs of Rust
/// become calls of the functions of `nautilus-jit`:
///
/// | Written | Becomes |
/// |---|---|
/// | the types `i64`, `&[T]`, `&mut [T]` | `Val<i64>`, `Slice<T>`, `SliceMut<T>` |
/// | `let mut x = …`, `x = …`, `x += …` | `Var::new`, `Var::set` |
/// | `a < b`, `a == b`, `a && b`, `!a` | `a.lt(b)`, `a.eq(b)`, `a.and(\|\| b)`, `!a` |
/// | `if`, `else` | `if_`, `if_else` |
/// | `while`, `loop`, `break`, `continue`, `return` | the function of that name |
/// | `for i in a..b`, `for i in (a..b).step_by(c)` | `for_`, `for_step` |
/// | `for x in slice` | `Slice::for_each` |
/// | `slice[i]`, `slice[i] = x` | `Slice::get`, `SliceMut::set` |
/// | `x as i64` | `x.cast::<i64>()` |
///
/// Everything is staged. `#[host]` in front of a `let`, `if`, `for`, `while`, `loop` or `match` leaves that construct to
/// Rust, which runs it while the function is built: `#[host] for c in [3.0, 2.0]` unrolls a loop, and
/// `#[host] if WITH_FILTER` decides what is compiled. `host!(…)` does the same for an expression. The arguments of other
/// macros stay as they are.
#[proc_macro_attribute]
pub fn function(arguments: TokenStream, item: TokenStream) -> TokenStream {
    let function = parse_macro_input!(item as ItemFn);
    let expanded = if arguments.is_empty() {
        expand(function)
    } else {
        Err(Error::new(Span::call_site(), "`function` takes no arguments"))
    };
    expanded.unwrap_or_else(Error::into_compile_error).into()
}

fn expand(mut function: ItemFn) -> Result<Tokens> {
    let signature = &function.sig;
    if let Some(token) = signature
        .asyncness
        .map(|t| t.span)
        .or(signature.constness.map(|t| t.span))
    {
        return Err(Error::new(token, "a staged function is neither `async` nor `const`"));
    }
    let mut stage = Stage::default();
    let mut outer = HashSet::new();
    let mut prologue = Vec::new();
    for argument in &mut function.sig.inputs {
        let FnArg::Typed(argument) = argument else { continue };
        *argument.ty = staged_type(&argument.ty);
        make_variables(&mut argument.pat, &mut outer, &mut prologue);
    }
    if let ReturnType::Type(_, host) = &mut function.sig.output {
        if !matches!(&**host, Type::Tuple(tuple) if tuple.elems.is_empty()) {
            stage.returns = Some((**host).clone());
            **host = parse_quote_spanned!(host.span()=> <#host as ::nautilus_jit::HostReturn>::Staged);
        }
    }
    if stage.returns.is_some() {
        return_from_tail(&mut function.block);
    }
    stage.variables.push(outer);
    stage.visit_block_mut(&mut function.block);
    if let Some(error) = stage.error {
        return Err(error);
    }

    let (attributes, visibility, signature) = (&function.attrs, &function.vis, &function.sig);
    let mut statements = mem::take(&mut function.block.stmts);
    if let (Some(host), Some(Stmt::Expr(tail, None))) = (&stage.returns, statements.last_mut()) {
        // a constant is a result as well
        *tail = parse_quote_spanned!(tail.span()=> ::nautilus_jit::IntoVal::<#host>::into_val(#tail));
    }
    Ok(quote! {
        #(#attributes)* #[allow(unused_braces, unused_parens)] #visibility #signature { #(#prologue)* #(#statements)* }
    })
}

/// The staged form of a type in a signature or of a variable.
fn staged_type(host: &Type) -> Type {
    match host {
        Type::Reference(reference) => {
            if let Type::Slice(slice) = &*reference.elem {
                let element = &slice.elem;
                let span = host.span();
                return match reference.mutability {
                    None => parse_quote_spanned!(span=> ::nautilus_jit::Slice<#element>),
                    Some(_) => parse_quote_spanned!(span=> ::nautilus_jit::SliceMut<#element>),
                };
            }
        }
        // one that is written in its staged form
        Type::Path(path) => {
            const STAGED: [&str; 6] = ["Val", "Var", "Slice", "SliceMut", "Ptr", "ConstPtr"];
            let name = path.path.segments.last().map(|segment| segment.ident.to_string());
            if name.is_some_and(|name| STAGED.contains(&&*name)) {
                return host.clone();
            }
        }
        Type::Infer(_) => return host.clone(),
        _ => {}
    }
    parse_quote_spanned!(host.span()=> <#host as ::nautilus_jit::Param>::Staged)
}

/// `return x;` at the end of a function is its value.
fn return_from_tail(block: &mut Block) {
    let Some(Stmt::Expr(last, semicolon)) = block.stmts.last_mut() else {
        return;
    };
    match last {
        Expr::Return(result) => {
            if let Some(result) = result.expr.take() {
                *last = *result;
                *semicolon = None;
            }
        }
        Expr::If(branch) if !is_host(&branch.attrs) => {
            let mut branch = branch;
            loop {
                return_from_tail(&mut branch.then_branch);
                match branch.else_branch.as_mut().map(|(_, otherwise)| &mut **otherwise) {
                    Some(Expr::If(next)) => branch = next,
                    Some(Expr::Block(last)) => return return_from_tail(&mut last.block),
                    _ => return,
                }
            }
        }
        _ => {}
    }
}

/// Makes a staged variable of every name that `pattern` declares with `mut`, and notes the names it declares.
fn make_variables(pattern: &mut Pat, variables: &mut HashSet<String>, statements: &mut Vec<Stmt>) {
    struct Names<'a>(&'a mut HashSet<String>, &'a mut Vec<Stmt>);
    impl VisitMut for Names<'_> {
        fn visit_pat_ident_mut(&mut self, pattern: &mut PatIdent) {
            let name = &pattern.ident;
            if pattern.mutability.take().is_some() {
                self.0.insert(name.to_string());
                self.1
                    .push(parse_quote_spanned!(name.span()=> let #name = ::nautilus_jit::Var::new(#name);));
            } else {
                self.0.remove(&name.to_string());
            }
        }
        fn visit_expr_mut(&mut self, _: &mut Expr) {}
    }
    Names(variables, statements).visit_pat_mut(pattern);
}

fn is_host(attributes: &[Attribute]) -> bool {
    attributes.iter().any(|attribute| attribute.path().is_ident("host"))
}
/// Takes `#[host]` away and returns whether it was there.
fn take_host(attributes: &mut Vec<Attribute>) -> bool {
    let count = attributes.len();
    attributes.retain(|attribute| !attribute.path().is_ident("host"));
    attributes.len() != count
}

/// Replaces every `host!(…)` in code of the host by what is in it.
struct Unwrap;
impl VisitMut for Unwrap {
    fn visit_expr_mut(&mut self, expression: &mut Expr) {
        if let Expr::Macro(call) = expression {
            if let Some(Ok(inner)) = in_host_macro(&call.mac) {
                *expression = inner;
            }
        }
        visit_mut::visit_expr_mut(self, expression);
    }
    fn visit_item_mut(&mut self, _: &mut Item) {}
}
/// What is in a `host!(…)`.
fn in_host_macro(call: &Macro) -> Option<Result<Expr>> {
    call.path.is_ident("host").then(|| {
        let mut inner = call.parse_body::<Expr>()?;
        Unwrap.visit_expr_mut(&mut inner);
        Ok(parse_quote_spanned!(call.path.span()=> (#inner)))
    })
}

/// Whether control never reaches the end of the block, as far as the last statement tells.
fn diverges(block: &Block) -> bool {
    matches!(
        block.stmts.last(),
        Some(Stmt::Expr(Expr::Return(_) | Expr::Break(_) | Expr::Continue(_), _))
    )
}

/// A literal or the name of a constant: something that has no methods to compare it with a staged value.
fn is_constant(expression: &Expr) -> bool {
    match expression {
        Expr::Lit(_) => true,
        Expr::Unary(ExprUnary {
            op: UnOp::Neg(_), expr, ..
        }) => is_constant(expr),
        Expr::Paren(inner) => is_constant(&inner.expr),
        Expr::Cast(cast) => is_constant(&cast.expr),
        Expr::Path(path) => path.path.segments.last().is_some_and(|segment| {
            let name = segment.ident.to_string();
            name.chars().any(char::is_uppercase) && !name.chars().any(char::is_lowercase)
        }),
        _ => false,
    }
}

/// A name or a literal.
fn is_simple(expression: &Expr) -> bool {
    match expression {
        Expr::Paren(inner) => is_simple(&inner.expr),
        Expr::Lit(_) | Expr::Path(_) => true,
        _ => false,
    }
}

/// `(a..b)` or `(a..b).step_by(c)`.
fn range(expression: &Expr) -> Option<(&ExprRange, Option<&Expr>)> {
    match expression {
        Expr::Paren(inner) => range(&inner.expr),
        Expr::Range(range) => Some((range, None)),
        Expr::MethodCall(call) if call.method == "step_by" && call.args.len() == 1 => match range(&call.receiver) {
            Some((range, None)) => Some((range, call.args.first())),
            _ => None,
        },
        _ => None,
    }
}

#[derive(Default)]
struct Stage {
    returns: Option<Type>,
    /// The names of staged variables, for each scope. A name in an inner scope that is none hides an outer one.
    variables: Vec<HashSet<String>>,
    /// Whether the loops around are staged.
    loops: Vec<bool>,
    /// Inside of a closure, where `return` leaves the closure.
    in_closure: bool,
    error: Option<Error>,
}

impl Stage {
    fn fail(&mut self, place: &impl ToTokens, message: &str) {
        let error = Error::new_spanned(place, message);
        match &mut self.error {
            Some(errors) => errors.combine(error),
            None => self.error = Some(error),
        }
    }

    /// The staged variable that the expression names.
    fn variable(&self, expression: &Expr) -> Option<Ident> {
        let Expr::Path(path) = expression else { return None };
        let name = path.path.get_ident()?;
        self.variables
            .last()
            .filter(|names| names.contains(&name.to_string()))
            .map(|_| name.clone())
    }

    /// Visits what is inside of a scope that declares the names of `pattern`.
    fn in_scope(&mut self, pattern: Option<&mut Pat>, statements: &mut Vec<Stmt>, visit: impl FnOnce(&mut Self)) {
        let mut names = self.variables.last().cloned().unwrap_or_default();
        if let Some(pattern) = pattern {
            make_variables(pattern, &mut names, statements);
        }
        self.variables.push(names);
        visit(self);
        self.variables.pop();
    }

    /// Visits the body of a loop and returns it with the declarations of its pattern.
    fn loop_body(&mut self, staged: bool, pattern: Option<&mut Pat>, body: &mut Block) {
        self.loops.push(staged);
        let mut statements = Vec::new();
        self.in_scope(pattern, &mut statements, |stage| stage.visit_block_mut(body));
        body.stmts.splice(0..0, statements);
        self.loops.pop();
    }

    /// The arm of an `if` whose value is used: a literal alone does not say that it is staged.
    fn arm(block: &Block) -> Tokens {
        match block.stmts.last() {
            Some(Stmt::Expr(tail, None)) if is_constant(tail) => {
                let statements = &block.stmts[..block.stmts.len() - 1];
                let value = quote_spanned!(tail.span()=> ::nautilus_jit::Val::from(#tail));
                quote!({ #(#statements)* #value })
            }
            _ => block.to_token_stream(),
        }
    }

    fn staged_if(&mut self, mut branch: ExprIf) -> Expr {
        let span = branch.if_token.span;
        if contains_let(&branch.cond) {
            self.fail(
                &branch.cond,
                "`if let` is not staged: `#[host]` runs it while the function is built",
            );
        }
        self.visit_expr_mut(&mut branch.cond);
        let leaves = diverges(&branch.then_branch);
        self.visit_block_mut(&mut branch.then_branch);
        let condition = &branch.cond;
        let then = Self::arm(&branch.then_branch);
        let Some((_, otherwise)) = &mut branch.else_branch else {
            return parse_quote_spanned!(span=> ::nautilus_jit::if_(#condition, || #then));
        };
        let otherwise_leaves = matches!(&**otherwise, Expr::Block(last) if diverges(&last.block));
        self.visit_expr_mut(otherwise);
        let otherwise = match &**otherwise {
            Expr::Block(last) => Self::arm(&last.block),
            other => other.to_token_stream(),
        };
        match (leaves, otherwise_leaves) {
            // only one of the arms gives a value
            (true, false) => parse_quote_spanned!(span=> {
                ::nautilus_jit::if_(#condition, || #then);
                #otherwise
            }),
            (false, true) => parse_quote_spanned!(span=> {
                ::nautilus_jit::if_(!(#condition), || #otherwise);
                #then
            }),
            _ => parse_quote_spanned!(span=> ::nautilus_jit::if_else(#condition, || #then, || #otherwise)),
        }
    }

    fn staged_for(&mut self, mut each: ExprForLoop) -> Expr {
        let span = each.for_token.span;
        self.visit_label(&each.label);
        self.loop_body(true, Some(&mut each.pat), &mut each.body);
        let (pattern, body) = (&each.pat, &each.body);
        if let Some((range, step)) = range(&each.expr) {
            let (mut start, mut end, mut step) = (range.start.clone(), range.end.clone(), step.cloned());
            let limits = range.limits;
            for part in [start.as_deref_mut(), end.as_deref_mut(), step.as_mut()]
                .into_iter()
                .flatten()
            {
                self.visit_expr_mut(part);
            }
            let (Some(start), Some(end), RangeLimits::HalfOpen(_)) = (start, end, limits) else {
                self.fail(&each.expr, "a staged `for` counts over a range `a..b`");
                return Expr::ForLoop(each);
            };
            return match step {
                None => parse_quote_spanned!(span=> ::nautilus_jit::for_(#start, #end, |#pattern| #body)),
                Some(step) => {
                    parse_quote_spanned!(span=> ::nautilus_jit::for_step(#start, #end, #step, |#pattern| #body))
                }
            };
        }
        self.visit_expr_mut(&mut each.expr);
        let values = &each.expr;
        parse_quote_spanned!(span=> ::nautilus_jit::__private::for_each(#values, |#pattern| #body))
    }

    fn visit_label(&mut self, label: &Option<Label>) {
        if let Some(label) = label {
            self.fail(label, "a staged loop has no label");
        }
    }

    /// `left = right`, and `left op= right` with an operator.
    fn assignment(&mut self, left: &mut Expr, operator: Option<BinOp>, right: &mut Expr) -> Option<Expr> {
        let span = left.span();
        if let Some(variable) = self.variable(left) {
            self.visit_expr_mut(right);
            return Some(match operator {
                None => parse_quote_spanned!(span=> #variable.set(#right)),
                Some(operator) => parse_quote_spanned!(span=> #variable.set(#variable #operator (#right))),
            });
        }
        if let Expr::Index(element) = left {
            self.visit_expr_mut(&mut element.expr);
            self.visit_expr_mut(&mut element.index);
            self.visit_expr_mut(right);
            let (values, index) = (&element.expr, &element.index);
            return Some(match operator {
                None => parse_quote_spanned!(span=> (#values).set(#index, #right)),
                // the index is computed once
                Some(operator) => parse_quote_spanned!(span=> {
                    let (values, index) = (#values, #index);
                    values.set(index, values.get(index) #operator (#right))
                }),
            });
        }
        None
    }

    fn binary(&mut self, binary: &ExprBinary) -> Option<Expr> {
        let (left, right, span) = (&binary.left, &binary.right, binary.op.span());
        if let BinOp::And(_) = binary.op {
            return Some(parse_quote_spanned!(span=> (#left).and(|| #right)));
        }
        if let BinOp::Or(_) = binary.op {
            return Some(parse_quote_spanned!(span=> (#left).or(|| #right)));
        }
        let (method, mirrored) = match binary.op {
            BinOp::Eq(_) => ("eq", "eq"),
            BinOp::Ne(_) => ("ne", "ne"),
            BinOp::Lt(_) => ("lt", "gt"),
            BinOp::Le(_) => ("le", "ge"),
            BinOp::Gt(_) => ("gt", "lt"),
            BinOp::Ge(_) => ("ge", "le"),
            _ => return None,
        };
        let (left, method, right) = if is_constant(left) {
            (right, mirrored, left)
        } else {
            (left, method, right)
        };
        let method = Ident::new(method, span);
        Some(parse_quote_spanned!(span=> (#left).#method(#right)))
    }
}

fn contains_let(expression: &Expr) -> bool {
    struct Find(bool);
    impl Visit<'_> for Find {
        fn visit_expr_let(&mut self, _: &ExprLet) {
            self.0 = true;
        }
        fn visit_expr_closure(&mut self, _: &ExprClosure) {}
        fn visit_block(&mut self, _: &Block) {}
    }
    let mut find = Find(false);
    visit::visit_expr(&mut find, expression);
    find.0
}

fn compound(operator: &BinOp) -> Option<BinOp> {
    let span = operator.span();
    Some(match operator {
        BinOp::AddAssign(_) => parse_quote_spanned!(span=> +),
        BinOp::SubAssign(_) => parse_quote_spanned!(span=> -),
        BinOp::MulAssign(_) => parse_quote_spanned!(span=> *),
        BinOp::DivAssign(_) => parse_quote_spanned!(span=> /),
        BinOp::RemAssign(_) => parse_quote_spanned!(span=> %),
        BinOp::BitXorAssign(_) => parse_quote_spanned!(span=> ^),
        BinOp::BitAndAssign(_) => parse_quote_spanned!(span=> &),
        BinOp::BitOrAssign(_) => parse_quote_spanned!(span=> |),
        BinOp::ShlAssign(_) => parse_quote_spanned!(span=> <<),
        BinOp::ShrAssign(_) => parse_quote_spanned!(span=> >>),
        _ => return None,
    })
}

impl VisitMut for Stage {
    fn visit_block_mut(&mut self, block: &mut Block) {
        self.in_scope(None, &mut Vec::new(), |stage| {
            let count = block.stmts.len();
            let mut statements = Vec::with_capacity(count);
            for (at, mut statement) in mem::take(&mut block.stmts).into_iter().enumerate() {
                let mut variables = Vec::new();
                if let Stmt::Macro(call) = &statement {
                    if call.mac.path.is_ident("host") {
                        let call = ExprMacro {
                            attrs: Vec::new(),
                            mac: call.mac.clone(),
                        };
                        statement = Stmt::Expr(Expr::Macro(call), Some(Default::default()));
                    }
                }
                match &mut statement {
                    Stmt::Local(local) => stage.local(local, &mut variables),
                    Stmt::Expr(expression, semicolon) => {
                        stage.visit_expr_mut(expression);
                        // a call needs one where an `if` or a loop did not
                        if at + 1 < count && semicolon.is_none() {
                            *semicolon = Some(token::Semi(expression.span()));
                        }
                    }
                    // an item is ordinary Rust, and a macro has arguments that nobody else understands
                    Stmt::Item(_) | Stmt::Macro(_) => {}
                }
                statements.push(statement);
                statements.append(&mut variables);
            }
            block.stmts = statements;
        });
    }

    fn visit_expr_mut(&mut self, expression: &mut Expr) {
        let host = match expression {
            Expr::If(e) => take_host(&mut e.attrs),
            Expr::ForLoop(e) => take_host(&mut e.attrs),
            Expr::While(e) => take_host(&mut e.attrs),
            Expr::Loop(e) => take_host(&mut e.attrs),
            Expr::Match(e) => take_host(&mut e.attrs),
            _ => false,
        };
        let placeholder = || Expr::Verbatim(Tokens::new());
        match expression {
            Expr::Macro(call) => match in_host_macro(&call.mac) {
                Some(Ok(inner)) => *expression = inner,
                Some(Err(error)) => self.fail(&call.mac, &error.to_string()),
                // the arguments are for the macro to understand
                None => {}
            },

            // what decides is for Rust; what is inside is staged as before
            Expr::If(branch) if host => {
                Unwrap.visit_expr_mut(&mut branch.cond);
                self.visit_block_mut(&mut branch.then_branch);
                if let Some((_, otherwise)) = &mut branch.else_branch {
                    if let Expr::If(next) = &mut **otherwise {
                        next.attrs.push(parse_quote!(#[host]));
                    }
                    self.visit_expr_mut(otherwise);
                }
            }
            Expr::ForLoop(each) if host => {
                Unwrap.visit_expr_mut(&mut each.expr);
                self.loop_body(false, Some(&mut each.pat), &mut each.body);
            }
            Expr::While(each) if host => {
                Unwrap.visit_expr_mut(&mut each.cond);
                self.loop_body(false, None, &mut each.body);
            }
            Expr::Loop(each) if host => self.loop_body(false, None, &mut each.body),
            Expr::Match(choice) if host => {
                Unwrap.visit_expr_mut(&mut choice.expr);
                for arm in &mut choice.arms {
                    let mut statements = Vec::new();
                    self.in_scope(Some(&mut arm.pat), &mut statements, |stage| {
                        stage.visit_expr_mut(&mut arm.body)
                    });
                    if !statements.is_empty() {
                        let body = &arm.body;
                        *arm.body = parse_quote!({ #(#statements)* #body });
                    }
                }
            }

            Expr::If(_) => {
                let Expr::If(branch) = mem::replace(expression, placeholder()) else {
                    unreachable!()
                };
                *expression = self.staged_if(branch);
            }
            Expr::ForLoop(_) => {
                let Expr::ForLoop(each) = mem::replace(expression, placeholder()) else {
                    unreachable!()
                };
                *expression = self.staged_for(each);
            }
            Expr::While(each) => {
                if contains_let(&each.cond) {
                    self.fail(
                        &each.cond,
                        "`while let` is not staged: `#[host]` runs it while the function is built",
                    );
                }
                self.visit_label(&each.label);
                self.visit_expr_mut(&mut each.cond);
                self.loop_body(true, None, &mut each.body);
                let (condition, body, span) = (&each.cond, &each.body, each.while_token.span);
                *expression = parse_quote_spanned!(span=> ::nautilus_jit::while_(|| #condition, || #body));
            }
            Expr::Loop(each) => {
                self.visit_label(&each.label);
                self.loop_body(true, None, &mut each.body);
                let (body, span) = (&each.body, each.loop_token.span);
                *expression = parse_quote_spanned!(span=> ::nautilus_jit::loop_(|| #body));
            }
            Expr::Match(_) => self.fail(
                expression,
                "`match` is not staged: use `if`, or `#[host]` if the value is known while the function is built",
            ),
            Expr::Break(leave) if self.loops.last() != Some(&false) => {
                if leave.label.is_some() || leave.expr.is_some() {
                    self.fail(leave, "a staged `break` has neither a label nor a value");
                }
                *expression = parse_quote_spanned!(leave.break_token.span=> ::nautilus_jit::break_());
            }
            Expr::Continue(next) if self.loops.last() != Some(&false) => {
                if next.label.is_some() {
                    self.fail(next, "a staged `continue` has no label");
                }
                *expression = parse_quote_spanned!(next.continue_token.span=> ::nautilus_jit::continue_());
            }
            Expr::Return(result) if !self.in_closure => {
                let span = result.return_token.span;
                *expression = match (&mut result.expr, self.returns.clone()) {
                    (Some(result), Some(host)) => {
                        self.visit_expr_mut(result);
                        parse_quote_spanned!(span=> ::nautilus_jit::return_::<#host>(#result))
                    }
                    (None, None) => parse_quote_spanned!(span=> ::nautilus_jit::return_void()),
                    // Rust explains it
                    _ => return,
                };
            }

            Expr::Closure(closure) => {
                let outer = (mem::take(&mut self.loops), mem::replace(&mut self.in_closure, true));
                let mut names = self.variables.last().cloned().unwrap_or_default();
                let mut statements = Vec::new();
                for input in &mut closure.inputs {
                    make_variables(input, &mut names, &mut statements);
                }
                self.variables.push(names);
                self.visit_expr_mut(&mut closure.body);
                self.variables.pop();
                if !statements.is_empty() {
                    let body = &closure.body;
                    *closure.body = parse_quote!({ #(#statements)* #body });
                }
                (self.loops, self.in_closure) = outer;
            }

            Expr::Assign(assign) => match self.assignment(&mut assign.left, None, &mut assign.right) {
                Some(new) => *expression = new,
                None => visit_mut::visit_expr_mut(self, expression),
            },
            Expr::Binary(binary) => {
                if let Some(operator) = compound(&binary.op) {
                    if let Some(new) = self.assignment(&mut binary.left, Some(operator), &mut binary.right) {
                        *expression = new;
                        return;
                    }
                }
                // An operation reads its operands itself. A copy is needed only if the other operand can change them.
                let copies = !(is_simple(&binary.left) && is_simple(&binary.right));
                for operand in [&mut binary.left, &mut binary.right] {
                    if copies || self.variable(operand).is_none() {
                        self.visit_expr_mut(operand);
                    }
                }
                if let Some(new) = self.binary(binary) {
                    *expression = new;
                }
            }
            Expr::Index(element) => {
                self.visit_expr_mut(&mut element.expr);
                self.visit_expr_mut(&mut element.index);
                let (values, index, span) = (&element.expr, &element.index, element.bracket_token.span.join());
                *expression = parse_quote_spanned!(span=> (#values).get(#index));
            }
            Expr::Cast(cast) if !is_constant(&cast.expr) => {
                self.visit_expr_mut(&mut cast.expr);
                let (value, target, span) = (&cast.expr, &cast.ty, cast.as_token.span);
                *expression = parse_quote_spanned!(span=> (#value).cast::<#target>());
            }
            Expr::Path(_) => {
                if let Some(variable) = self.variable(expression) {
                    *expression = parse_quote_spanned!(variable.span()=> #variable.get());
                }
            }
            _ => visit_mut::visit_expr_mut(self, expression),
        }
    }

    // `S { x }` reads the variable `x`
    fn visit_field_value_mut(&mut self, field: &mut FieldValue) {
        if field.colon_token.is_none() && self.variable(&field.expr).is_some() {
            field.colon_token = Some(Default::default());
        }
        self.visit_expr_mut(&mut field.expr);
    }

    // the length of an array, for example, is a constant of Rust
    fn visit_type_mut(&mut self, _: &mut Type) {}
    fn visit_generic_argument_mut(&mut self, _: &mut GenericArgument) {}
    fn visit_expr_const_mut(&mut self, _: &mut ExprConst) {}
}

impl Stage {
    fn local(&mut self, local: &mut Local, variables: &mut Vec<Stmt>) {
        if take_host(&mut local.attrs) {
            Unwrap.visit_local_mut(local);
            struct Forget<'a>(&'a mut HashSet<String>);
            impl Visit<'_> for Forget<'_> {
                fn visit_pat_ident(&mut self, pattern: &PatIdent) {
                    self.0.remove(&pattern.ident.to_string());
                }
            }
            if let Some(scope) = self.variables.last_mut() {
                Forget(scope).visit_pat(&local.pat);
            }
            return;
        }
        if let Some(init) = &mut local.init {
            if init.diverge.is_some() {
                self.fail(
                    &local.pat,
                    "`let … else` is not staged: `#[host]` runs it while the function is built",
                );
            }
            self.visit_expr_mut(&mut init.expr);
        }
        if let Pat::Type(typed) = &mut local.pat {
            let host = (*typed.ty).clone();
            *typed.ty = staged_type(&host);
            // the constants of an annotated variable are staged as well
            let changed = typed.ty.to_token_stream().to_string() != host.to_token_stream().to_string();
            if changed && !matches!(host, Type::Reference(_)) {
                if let Some(init) = &mut local.init {
                    let value = &init.expr;
                    *init.expr =
                        parse_quote_spanned!(value.span()=> ::nautilus_jit::IntoVal::<#host>::into_val(#value));
                }
            }
        }
        let mut names = self.variables.pop().unwrap_or_default();
        make_variables(&mut local.pat, &mut names, variables);
        self.variables.push(names);
        if let Some(Stmt::Local(variable)) = variables.first() {
            if local.init.is_none() {
                self.fail(&variable.pat, "a staged variable needs a first value");
            }
        }
    }
}
