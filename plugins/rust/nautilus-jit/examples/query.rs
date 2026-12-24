//! Compiles queries: the plan is data of the host, and what is compiled has no trace of it left.
//!
//! `cargo run --example query --features bundled`, or with `NAUTILUS_C_LIBRARY_DIR` instead of the feature.
use nautilus_jit::prelude::*;
use std::time::Instant;

/// An expression over the columns of a row.
enum Expr {
    Column(usize),
    Constant(i64),
    Add(Box<Expr>, Box<Expr>),
    Mul(Box<Expr>, Box<Expr>),
    Less(Box<Expr>, Box<Expr>),
}
use Expr::*;

impl Expr {
    /// What the interpreter of a database does for every row.
    fn interpret(&self, row: &[i64]) -> i64 {
        match self {
            Column(i) => row[*i],
            Constant(c) => *c,
            Add(a, b) => a.interpret(row).wrapping_add(b.interpret(row)),
            Mul(a, b) => a.interpret(row).wrapping_mul(b.interpret(row)),
            Less(a, b) => (a.interpret(row) < b.interpret(row)).into(),
        }
    }
    /// The same with `Val`: it runs once, while the query is compiled.
    fn compile(&self, row: &[Val<i64>]) -> Val<i64> {
        match self {
            Column(i) => row[*i],
            Constant(c) => (*c).into(),
            Add(a, b) => a.compile(row) + b.compile(row),
            Mul(a, b) => a.compile(row) * b.compile(row),
            Less(a, b) => a.compile(row).lt(b.compile(row)).cast::<i64>(),
        }
    }
}

const COLUMNS: usize = 3;

fn main() -> nautilus_jit::Result<()> {
    // select sum(a * b + 7) from rows where a + c < 900
    let boxed = Box::new;
    let filter = Less(boxed(Add(boxed(Column(0)), boxed(Column(2)))), boxed(Constant(900)));
    let output = Add(boxed(Mul(boxed(Column(0)), boxed(Column(1)))), boxed(Constant(7)));

    let started = Instant::now();
    let engine = Engine::new()?;
    let query = engine.compile_fn(|rows: Slice<i64>| {
        let sum = Var::new(0i64);
        for_step(0, rows.len(), COLUMNS, |start| {
            // an array of the host: this loop is unrolled
            let row: [_; COLUMNS] = std::array::from_fn(|column| rows.get(start + column));
            if_(filter.compile(&row).ne(0), || sum.set(sum + output.compile(&row)));
        });
        sum.get()
    })?;
    println!("compiled in {:?}", started.elapsed());

    let rows: Vec<i64> = (0..3_000_000i64).map(|i| i * 7919 % 1000).collect();
    let started = Instant::now();
    let interpreted = rows
        .chunks(COLUMNS)
        .filter(|row| filter.interpret(row) != 0)
        .fold(0i64, |sum, row| sum.wrapping_add(output.interpret(row)));
    println!("interpreted: {interpreted} in {:?}", started.elapsed());
    let started = Instant::now();
    let compiled = query.call(&rows)?;
    println!("compiled:    {compiled} in {:?}", started.elapsed());
    assert_eq!(compiled, interpreted);
    Ok(())
}
