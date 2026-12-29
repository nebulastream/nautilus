// Objects and containers (untraced host state) mutated on one path of a traced branch, a traced operation
// (bump) before the state is read. Tests the lint rule "C++ state derived from a traced condition must not live
// across a traced operation", and when a different set of alive vals keeps the two paths apart.
#pragma once
#include "Common.hpp"
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <nautilus/static.hpp>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace bdt::objects {
using namespace bdt;

template <class I>
I num(size_t n) {
	return I(static_cast<int64_t>(n));
}

// ---- std::vector<int> ----

BDT_CASE(obj_vecIntPush) {
	std::vector<int> v;
	if (a > b) {
		v.push_back(1);
	}
	bump(out, 1);
	return num<I>(v.size());
}

/// control: the size is read before the next traced operation
BDT_CASE(obj_vecIntPushReadFirst) {
	std::vector<int> v;
	if (a > b) {
		v.push_back(1);
	}
	if (!v.empty()) {
		return a * I(10);
	}
	return a + I(100);
}

/// both paths push, different values
BDT_CASE(obj_vecIntPushBothDiff) {
	std::vector<int> v;
	if (a > b) {
		v.push_back(1);
	} else {
		v.push_back(2);
	}
	bump(out, 1);
	return I(static_cast<int64_t>(v[0]));
}

/// control: both paths push the same value
BDT_CASE(obj_vecIntPushBothSame) {
	std::vector<int> v;
	if (a > b) {
		v.push_back(7);
	} else {
		v.push_back(7);
	}
	bump(out, 1);
	return I(static_cast<int64_t>(v[0]) + 1);
}

/// control: push then pop on one path, the state is equal on both paths
BDT_CASE(obj_vecIntPushPop) {
	std::vector<int> v {3};
	if (a > b) {
		v.push_back(1);
		v.pop_back();
	}
	bump(out, 1);
	return num<I>(v.size());
}

BDT_CASE(obj_vecIntPop) {
	std::vector<int> v {1, 2};
	if (a > b) {
		v.pop_back();
	}
	bump(out, 1);
	return num<I>(v.size());
}

BDT_CASE(obj_vecIntClear) {
	std::vector<int> v {1, 2, 3};
	if (a > b) {
		v.clear();
	}
	bump(out, 1);
	return num<I>(v.size());
}

BDT_CASE(obj_vecIntResize) {
	std::vector<int> v {1};
	if (a > b) {
		v.resize(4, 5);
	}
	bump(out, 1);
	return num<I>(v.size());
}

/// a static loop over the vector after the traced operation
BDT_CASE(obj_vecIntIterate) {
	std::vector<int> v {1};
	if (a > b) {
		v.push_back(10);
	}
	bump(out, 1);
	I sum = a;
	for (auto& x : nautilus::static_iterable(v)) {
		sum = sum + I(static_cast<int64_t>(x));
	}
	return sum;
}

// ---- std::vector<I> (the alive vals differ between the paths) ----

/// one path pushes a val: one more val alive at the traced operation
BDT_CASE(obj_vecValPush) {
	std::vector<I> v;
	if (a > b) {
		v.push_back(a);
	}
	bump(out, 1);
	return num<I>(v.size());
}

/// both paths push one val each: the same number of vals alive
BDT_CASE(obj_vecValPushBoth) {
	std::vector<I> v;
	int k = 0;
	if (a > b) {
		v.push_back(a);
		k = 1;
	} else {
		v.push_back(b);
		k = 2;
	}
	bump(out, 1);
	return v[0] + I(static_cast<int64_t>(k));
}

/// both paths push, a different number of vals
BDT_CASE(obj_vecValPushBothCount) {
	std::vector<I> v;
	if (a > b) {
		v.push_back(a);
		v.push_back(a);
	} else {
		v.push_back(b);
	}
	bump(out, 1);
	return num<I>(v.size()) * I(10) + v[0];
}

/// one path pops a val: one val less alive
BDT_CASE(obj_vecValPop) {
	std::vector<I> v {a, b};
	if (a > b) {
		v.pop_back();
	}
	bump(out, 1);
	return num<I>(v.size());
}

/// static loop over the vals after the traced operation
BDT_CASE(obj_vecValIterate) {
	std::vector<I> v {a};
	if (a > b) {
		v.push_back(b);
	}
	bump(out, 1);
	I sum = I(1000);
	for (auto& x : nautilus::static_iterable(v)) {
		sum = sum + x;
	}
	return sum;
}

/// the extra val is gone again (vector cleared) at the traced operation, the plain flag is not
BDT_CASE(obj_vecValPushClear) {
	std::vector<I> v;
	int k = 0;
	if (a > b) {
		v.push_back(a);
		k = 1;
	}
	v.clear();
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

/// the extra val lives over a first traced operation, dies, then a second traced operation before the read
BDT_CASE(obj_vecValDiesBetweenOps) {
	int k = 0;
	{
		std::vector<I> v;
		if (a > b) {
			v.push_back(a);
			k = 1;
		}
		bump(out, 2);
	}
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

// ---- maps and sets ----

BDT_CASE(obj_mapIntInsert) {
	std::map<int, int> m;
	if (a > b) {
		m[1] = 5;
	}
	bump(out, 1);
	return num<I>(m.size());
}

BDT_CASE(obj_mapIntErase) {
	std::map<int, int> m {{1, 1}, {2, 2}};
	if (a > b) {
		m.erase(1);
	}
	bump(out, 1);
	return num<I>(m.size());
}

BDT_CASE(obj_unorderedMapIntInsert) {
	std::unordered_map<int, int> m;
	if (a > b) {
		m.emplace(3, 4);
	}
	bump(out, 1);
	return num<I>(m.count(3));
}

BDT_CASE(obj_setInsert) {
	std::set<int> s {1};
	if (a > b) {
		s.insert(2);
	}
	bump(out, 1);
	return num<I>(s.size());
}

/// map of vals: a val inserted on one path
BDT_CASE(obj_mapValInsert) {
	std::map<int, I> m;
	if (a > b) {
		m.insert_or_assign(1, a);
	}
	bump(out, 1);
	return num<I>(m.size());
}

/// map of vals: a val erased on one path
BDT_CASE(obj_mapValErase) {
	std::map<int, I> m;
	m.insert_or_assign(1, a);
	m.insert_or_assign(2, b);
	if (a > b) {
		m.erase(2);
	}
	bump(out, 1);
	return num<I>(m.size());
}

// ---- Record-like: field name -> val ----

template <class I>
struct Record {
	std::unordered_map<std::string, I> fields;
	void write(const std::string& name, I value) {
		fields.insert_or_assign(name, value);
	}
	bool has(const std::string& name) const {
		return fields.contains(name);
	}
};

/// a field written only on one path
BDT_CASE(obj_recordFieldOnePath) {
	Record<I> r;
	r.write("a", a);
	if (a > b) {
		r.write("x", b);
	}
	bump(out, 1);
	return r.has("x") ? I(1) : I(2);
}

/// a different field on each path: the same number of vals alive
BDT_CASE(obj_recordFieldEachPath) {
	Record<I> r;
	if (a > b) {
		r.write("x", a);
	} else {
		r.write("y", a);
	}
	bump(out, 1);
	return r.has("x") ? I(1) : I(2);
}

/// control: the field exists on both paths, one path overwrites the val
BDT_CASE(obj_recordFieldOverwrite) {
	Record<I> r;
	r.write("x", a);
	if (a > b) {
		r.write("x", b);
	}
	bump(out, 1);
	return r.fields.at("x") + I(10);
}

// ---- std::string ----

BDT_CASE(obj_stringAppend) {
	std::string s = "ab";
	if (a > b) {
		s += "cd";
	}
	bump(out, 1);
	return num<I>(s.size());
}

// ---- class with a val and a plain member ----

template <class I>
struct Acc {
	I sum;
	int n = 0;
	void add(I x) {
		sum = sum + x;
		++n;
	}
};

/// a member function changes the val and the plain counter on one path
BDT_CASE(obj_classSetter) {
	Acc<I> acc {I(0)};
	if (a > b) {
		acc.add(a);
	}
	bump(out, 1);
	return acc.sum + I(static_cast<int64_t>(acc.n) * 100);
}

/// assigned on both paths, the plain part differs
BDT_CASE(obj_classAssignDiff) {
	Acc<I> acc {I(0)};
	if (a > b) {
		acc = Acc<I> {a, 1};
	} else {
		acc = Acc<I> {b, 2};
	}
	bump(out, 1);
	return acc.sum + I(static_cast<int64_t>(acc.n) * 100);
}

/// control: assigned on both paths, the plain part is equal
BDT_CASE(obj_classAssignSame) {
	Acc<I> acc {I(0)};
	if (a > b) {
		acc = Acc<I> {a, 1};
	} else {
		acc = Acc<I> {b, 1};
	}
	bump(out, 1);
	return acc.sum + I(static_cast<int64_t>(acc.n) * 100);
}

/// control: a struct of vals only (val + val instead of val + int), changed on one path
template <class I>
struct ValPair {
	I v;
	I w;
};
BDT_CASE(obj_valOnlyStructOnePath) {
	ValPair<I> p {a, I(0)};
	if (a > b) {
		p.w = I(1);
	}
	bump(out, 1);
	return p.v + p.w * I(100);
}

// ---- callables ----

BDT_CASE(obj_stdFunctionReassign) {
	std::function<I(I)> f = [](I v) { return v + I(100); };
	if (a > b) {
		f = [](I v) { return v * I(10); };
	}
	bump(out, 1);
	return f(a);
}

template <class I>
I addHundred(I v) {
	return v + I(100);
}
template <class I>
I timesTen(I v) {
	return v * I(10);
}
BDT_CASE(obj_functionPointer) {
	I (*f)(I) = &addHundred<I>;
	if (a > b) {
		f = &timesTen<I>;
	}
	bump(out, 1);
	return f(a);
}

/// a lambda writes a captured reference on one path
BDT_CASE(obj_lambdaCaptureRef) {
	int k = 0;
	auto mark = [&k]() { k = 1; };
	if (a > b) {
		mark();
	}
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

/// a mutable lambda counts its calls in its own state
BDT_CASE(obj_lambdaMutableState) {
	auto next = [n = 0]() mutable { return ++n; };
	if (a > b) {
		next();
	}
	bump(out, 1);
	return I(static_cast<int64_t>(next()));
}

// ---- std::variant ----

BDT_CASE(obj_variantOtherAlt) {
	std::variant<int, double> v = 1;
	if (a > b) {
		v = 2.5;
	}
	bump(out, 1);
	return num<I>(v.index());
}

/// control: the same alternative and value on both paths
BDT_CASE(obj_variantSameAlt) {
	std::variant<int, double> v = 1;
	if (a > b) {
		v = 3;
	} else {
		v = 3;
	}
	bump(out, 1);
	return I(static_cast<int64_t>(std::get<int>(v)));
}

/// one path changes the alternative to a val
BDT_CASE(obj_variantToVal) {
	std::variant<int, I> v = 1;
	if (a > b) {
		v = a;
	}
	bump(out, 1);
	return num<I>(v.index());
}

/// both paths hold a val, in different alternatives
BDT_CASE(obj_variantValAlts) {
	std::variant<std::monostate, I, std::pair<int, I>> v;
	if (a > b) {
		v.template emplace<1>(a);
	} else {
		v.template emplace<2>(1, a);
	}
	bump(out, 1);
	return num<I>(v.index());
}

// ---- std::optional ----

BDT_CASE(obj_optionalInt) {
	std::optional<int> o;
	if (a > b) {
		o = 5;
	}
	bump(out, 1);
	return o.has_value() ? I(1) : I(2);
}

/// the val inside the optional dies on one path
BDT_CASE(obj_optionalValReset) {
	std::optional<I> o = a;
	if (a > b) {
		o.reset();
	}
	bump(out, 1);
	return o.has_value() ? I(1) : I(2);
}

/// both paths engage the optional: the same number of vals alive, a plain int differs
BDT_CASE(obj_optionalValBothPlainDiff) {
	std::optional<I> o;
	int k = 0;
	if (a > b) {
		o = a;
		k = 1;
	} else {
		o = b;
		k = 2;
	}
	bump(out, 1);
	return *o + I(static_cast<int64_t>(k) * 100);
}

/// engaged on one path, together with a plain int; the plain int is read, not the optional
BDT_CASE(obj_optionalValPlusInt) {
	std::optional<I> o;
	int k = 0;
	if (a > b) {
		o = a;
		k = 1;
	}
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

// ---- smart pointers and raw pointers ----

BDT_CASE(obj_uniquePtrInt) {
	std::unique_ptr<int> p;
	if (a > b) {
		p = std::make_unique<int>(4);
	}
	bump(out, 1);
	return p ? I(1) : I(2);
}

BDT_CASE(obj_uniquePtrVal) {
	std::unique_ptr<I> p;
	if (a > b) {
		p = std::make_unique<I>(a);
	}
	bump(out, 1);
	return p ? I(1) : I(2);
}

BDT_CASE(obj_sharedPtrReset) {
	auto p = std::make_shared<int>(4);
	if (a > b) {
		p.reset();
	}
	bump(out, 1);
	return p ? I(1) : I(2);
}

/// a raw pointer re-pointed to another int
BDT_CASE(obj_rawPtrRepoint) {
	int x = 1;
	int y = 2;
	int* p = &x;
	if (a > b) {
		p = &y;
	}
	bump(out, 1);
	return I(static_cast<int64_t>(*p));
}

/// a raw pointer re-pointed to another val: the same vals alive on both paths
BDT_CASE(obj_rawPtrRepointVal) {
	I x = a;
	I y = b;
	I* p = &x;
	if (a > b) {
		p = &y;
	}
	bump(out, 1);
	return *p + I(10);
}

// ---- writes through pointers and references ----

BDT_CASE(obj_writeThroughPtr) {
	bool flag = false;
	bool* p = &flag;
	if (a > b) {
		*p = true;
	}
	bump(out, 1);
	return flag ? I(1) : I(2);
}

BDT_CASE(obj_arrayElement) {
	std::array<int, 4> arr {};
	if (a > b) {
		arr[2] = 1;
	}
	bump(out, 1);
	return I(static_cast<int64_t>(arr[2]));
}

struct Settings {
	int member = 0;
};
template <class I>
void configure(I x, I y, Settings& s) {
	if (x > y) {
		s.member = 2;
	}
}
/// a helper writes a member of an object passed by reference
BDT_CASE(obj_refParamMember) {
	Settings s;
	configure(a, b, s);
	bump(out, 1);
	return I(static_cast<int64_t>(s.member));
}

// ---- when does a new val keep the paths apart ----

/// both paths engage the optional (a new val each), but it is reset before the traced operation
BDT_CASE(obj_optionalValBothResetBeforeOp) {
	std::optional<I> o;
	int k = 0;
	if (a > b) {
		o = a;
		k = 1;
	} else {
		o = b;
		k = 2;
	}
	o.reset();
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

/// a val temporary created in the branch, dead at the end of the branch
BDT_CASE(obj_valTempInBranch) {
	int k = 0;
	if (a > b) {
		I t = a + I(1);
		out[I(0)] = t;
		k = 1;
	}
	bump(out, 1);
	return I(static_cast<int64_t>(k));
}

/// a val in a vector assigned (not created) on one path, together with a plain int
BDT_CASE(obj_vecValAssignElement) {
	std::vector<I> v {a};
	int k = 0;
	if (a > b) {
		v[0] = b;
		k = 1;
	}
	bump(out, 1);
	return v[0] + I(static_cast<int64_t>(k) * 100);
}

#define BDT_HOST_OBJECTS_CASES(X)                                                                                              \
	X(obj_vecIntPush)                                                                                                          \
	X(obj_vecIntPushReadFirst)                                                                                                 \
	X(obj_vecIntPushBothDiff)                                                                                                  \
	X(obj_vecIntPushBothSame)                                                                                                  \
	X(obj_vecIntPushPop)                                                                                                       \
	X(obj_vecIntPop)                                                                                                           \
	X(obj_vecIntClear)                                                                                                         \
	X(obj_vecIntResize)                                                                                                        \
	X(obj_vecIntIterate)                                                                                                       \
	X(obj_vecValPush)                                                                                                          \
	X(obj_vecValPushBoth)                                                                                                      \
	X(obj_vecValPushBothCount)                                                                                                 \
	X(obj_vecValPop)                                                                                                           \
	X(obj_vecValIterate)                                                                                                       \
	X(obj_vecValPushClear)                                                                                                     \
	X(obj_vecValDiesBetweenOps)                                                                                                \
	X(obj_mapIntInsert)                                                                                                        \
	X(obj_mapIntErase)                                                                                                         \
	X(obj_unorderedMapIntInsert)                                                                                               \
	X(obj_setInsert)                                                                                                           \
	X(obj_mapValInsert)                                                                                                        \
	X(obj_mapValErase)                                                                                                         \
	X(obj_recordFieldOnePath)                                                                                                  \
	X(obj_recordFieldEachPath)                                                                                                 \
	X(obj_recordFieldOverwrite)                                                                                                \
	X(obj_stringAppend)                                                                                                        \
	X(obj_classSetter)                                                                                                         \
	X(obj_classAssignDiff)                                                                                                     \
	X(obj_classAssignSame)                                                                                                     \
	X(obj_valOnlyStructOnePath)                                                                                                \
	X(obj_stdFunctionReassign)                                                                                                 \
	X(obj_functionPointer)                                                                                                     \
	X(obj_lambdaCaptureRef)                                                                                                    \
	X(obj_lambdaMutableState)                                                                                                  \
	X(obj_variantOtherAlt)                                                                                                     \
	X(obj_variantSameAlt)                                                                                                      \
	X(obj_variantToVal)                                                                                                        \
	X(obj_variantValAlts)                                                                                                      \
	X(obj_optionalInt)                                                                                                         \
	X(obj_optionalValReset)                                                                                                    \
	X(obj_optionalValBothPlainDiff)                                                                                            \
	X(obj_optionalValPlusInt)                                                                                                  \
	X(obj_uniquePtrInt)                                                                                                        \
	X(obj_uniquePtrVal)                                                                                                        \
	X(obj_sharedPtrReset)                                                                                                      \
	X(obj_rawPtrRepoint)                                                                                                       \
	X(obj_rawPtrRepointVal)                                                                                                    \
	X(obj_writeThroughPtr)                                                                                                     \
	X(obj_arrayElement)                                                                                                        \
	X(obj_refParamMember)                                                                                                       \
	X(obj_optionalValBothResetBeforeOp)                                                                                        \
	X(obj_valTempInBranch)                                                                                                     \
	X(obj_vecValAssignElement)

} // namespace bdt::objects
