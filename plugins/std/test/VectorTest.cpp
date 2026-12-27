
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/std/vector.h"
#include "nautilus/val_std.hpp"

namespace nautilus::engine {

// --- Test structs ---

struct Point {
	int32_t x;
	int32_t y;
};

struct Pair {
	double first;
	double second;
	Pair() : first(0), second(0) {
	}
	Pair(double f, double s) : first(f), second(s) {
	}
};

// --- Element access (fundamental) ---

val<int32_t> vectorPushBackAndRead(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(42));
	return vec[val<size_t>(0)] + vec[val<size_t>(1)];
}

val<int32_t> vectorAt(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(x);
	vec.push_back(val<int32_t>(30));
	return vec.at(val<size_t>(1));
}

val<int32_t> vectorFrontBack(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(x);
	vec.push_back(val<int32_t>(30));
	return vec.front() + vec.back();
}

val<int32_t> vectorDataPtr(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(50));
	vec.push_back(val<int32_t>(60));
	auto ptr = vec.data();
	return ptr[val<size_t>(0)] + ptr[val<size_t>(1)] + ptr[val<size_t>(2)];
}

// --- Capacity ---

val<bool> vectorEmpty() {
	val<std::vector<int32_t>> vec;
	return vec.empty();
}

val<size_t> vectorNotEmptyAfterPush() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	return vec.size();
}

val<bool> vectorEmptyAfterClear() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.clear();
	return vec.empty();
}

val<size_t> vectorSize(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	return vec.size();
}

val<bool> vectorReserveCapacity() {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(100));
	auto cap = vec.capacity();
	return cap >= val<size_t>(100);
}

// --- Modifiers ---

val<int32_t> vectorClear(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.clear();
	vec.push_back(val<int32_t>(99));
	return vec[val<size_t>(0)];
}

val<int32_t> vectorPopBack() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.pop_back();
	return vec.back();
}

val<size_t> vectorResizeGrow() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.resize(val<size_t>(5));
	return vec.size();
}

val<int32_t> vectorResizeGrowReadsDefault() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(42));
	vec.resize(val<size_t>(3));
	return vec[val<size_t>(1)] + vec[val<size_t>(2)];
}

val<size_t> vectorResizeShrink() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.push_back(val<int32_t>(4));
	vec.resize(val<size_t>(2));
	return vec.size();
}

val<int32_t> vectorResizeWithValue(val<int32_t> fill) {
	val<std::vector<int32_t>> vec;
	vec.resize(val<size_t>(3), fill);
	return vec[val<size_t>(0)] + vec[val<size_t>(1)] + vec[val<size_t>(2)];
}

// --- Ownership & interop ---

val<std::vector<int32_t>*> vectorReturnPtr(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(100));
	return vec.release();
}

val<int32_t> vectorFromPtr(val<std::vector<int32_t>*> vec_ptr) {
	val<std::vector<int32_t>> vec(vec_ptr);
	auto result = vec[val<size_t>(0)] + vec[val<size_t>(1)];
	vec.release();
	return result;
}

// --- Assignment ---

val<int32_t> vectorAssign(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(20));
	val<std::vector<int32_t>> vec2;
	vec2 = vec;
	return vec2[val<size_t>(0)] + vec2[val<size_t>(1)];
}

// --- Subscript assignment (val<T&>) ---

val<int32_t> vectorAssignElement(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec[val<size_t>(1)] = x;
	return vec[val<size_t>(1)];
}

val<int32_t> vectorAssignOverwrite(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(99));
	vec[val<size_t>(0)] = x;
	return vec.front();
}

val<double> vectorAssignDouble(val<double> x) {
	val<std::vector<double>> vec;
	vec.push_back(val<double>(0.0));
	vec.push_back(val<double>(0.0));
	vec[val<size_t>(0)] = x;
	vec[val<size_t>(1)] = x + val<double>(1.0);
	return vec[val<size_t>(0)] + vec[val<size_t>(1)];
}

// --- Optimized capacity ops ---

val<int32_t> vectorAssignFront(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.front() = x;
	return vec[val<size_t>(0)];
}

val<int32_t> vectorAssignBack(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.back() = x;
	return vec[val<size_t>(1)];
}

val<int32_t> vectorAssignViaData(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	auto ptr = vec.data();
	ptr[val<size_t>(0)] = x;
	ptr[val<size_t>(1)] = x + val<int32_t>(1);
	ptr[val<size_t>(2)] = x + val<int32_t>(2);
	return vec[val<size_t>(0)] + vec[val<size_t>(1)] + vec[val<size_t>(2)];
}

val<int8_t> vectorAssignInt8(val<int8_t> x) {
	val<std::vector<int8_t>> vec;
	vec.push_back(val<int8_t>(0));
	vec[val<size_t>(0)] = x;
	return vec[val<size_t>(0)];
}

val<int64_t> vectorAssignInt64(val<int64_t> x) {
	val<std::vector<int64_t>> vec;
	vec.push_back(val<int64_t>(0));
	vec[val<size_t>(0)] = x;
	return vec[val<size_t>(0)];
}

val<float> vectorAssignFloat(val<float> x) {
	val<std::vector<float>> vec;
	vec.push_back(val<float>(0.0f));
	vec[val<size_t>(0)] = x;
	return vec[val<size_t>(0)];
}

// --- shrink_to_fit verification (capacity actually shrinks) ---

val<bool> vectorShrinkToFitActual() {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(1000));
	vec.push_back(val<int32_t>(1));
	auto cap_before = vec.capacity();
	vec.shrink_to_fit();
	auto cap_after = vec.capacity();
	return cap_after < cap_before;
}

// --- equals returning false ---

val<bool> vectorEqualsFalse() {
	val<std::vector<int32_t>> a;
	a.push_back(val<int32_t>(1));
	a.push_back(val<int32_t>(2));
	val<std::vector<int32_t>> b;
	b.push_back(val<int32_t>(1));
	b.push_back(val<int32_t>(3));
	return a.equals(b);
}

val<bool> vectorEqualsDifferentSize() {
	val<std::vector<int32_t>> a;
	a.push_back(val<int32_t>(1));
	val<std::vector<int32_t>> b;
	b.push_back(val<int32_t>(1));
	b.push_back(val<int32_t>(2));
	return a.equals(b);
}

// --- swap with pointer element type ---

val<int32_t> vectorSwapPtrs(val<int32_t*> a, val<int32_t*> b) {
	val<std::vector<int32_t*>> v1;
	v1.push_back(a);
	val<std::vector<int32_t*>> v2;
	v2.push_back(b);
	v1.swap(v2);
	return *v1[val<size_t>(0)] + *v2[val<size_t>(0)];
}

// --- Boundary sizes ---

val<size_t> vectorReserveZero() {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(0));
	return vec.size();
}

val<size_t> vectorResizeZero() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.resize(val<size_t>(0));
	return vec.size();
}

val<size_t> vectorSizeAfterPushPop() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.pop_back();
	return vec.size();
}

val<bool> vectorCapacityAfterReserve() {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(50));
	return vec.capacity() >= val<size_t>(50);
}

// --- New methods ---

val<bool> vectorMaxSize() {
	val<std::vector<int32_t>> vec;
	return vec.max_size() > val<size_t>(0);
}

val<bool> vectorShrinkToFit() {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(100));
	vec.push_back(val<int32_t>(1));
	vec.shrink_to_fit();
	return vec.capacity() < val<size_t>(100);
}

val<int32_t> vectorSwap(val<int32_t> x) {
	val<std::vector<int32_t>> a;
	a.push_back(x);
	a.push_back(val<int32_t>(2));
	val<std::vector<int32_t>> b;
	b.push_back(val<int32_t>(100));
	a.swap(b);
	return a[val<size_t>(0)] + b[val<size_t>(0)];
}

val<bool> vectorEquals() {
	val<std::vector<int32_t>> a;
	a.push_back(val<int32_t>(1));
	a.push_back(val<int32_t>(2));
	val<std::vector<int32_t>> b;
	b.push_back(val<int32_t>(1));
	b.push_back(val<int32_t>(2));
	return a.equals(b);
}

// --- Fundamental element types ---

val<double> vectorDouble(val<double> x) {
	val<std::vector<double>> vec;
	vec.push_back(x);
	vec.push_back(val<double>(3.14));
	return vec[val<size_t>(0)] + vec[val<size_t>(1)];
}

val<int64_t> vectorInt64(val<int64_t> x) {
	val<std::vector<int64_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int64_t>(1000000000000LL));
	return vec[val<size_t>(0)] + vec[val<size_t>(1)];
}

val<float> vectorFloat(val<float> x) {
	val<std::vector<float>> vec;
	vec.push_back(x);
	vec.push_back(val<float>(2.5f));
	return vec.front() + vec.back();
}

val<int8_t> vectorInt8(val<int8_t> x) {
	val<std::vector<int8_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int8_t>(10));
	return vec[val<size_t>(0)] + vec[val<size_t>(1)];
}

// --- Combined operations ---

val<int32_t> vectorBuildAndSum(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.reserve(val<size_t>(4));
	vec.push_back(x);
	vec.push_back(x + val<int32_t>(1));
	vec.push_back(x + val<int32_t>(2));
	vec.push_back(x + val<int32_t>(3));
	return vec[val<size_t>(0)] + vec[val<size_t>(1)] + vec[val<size_t>(2)] + vec[val<size_t>(3)];
}

val<size_t> vectorPopToEmpty() {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.pop_back();
	vec.pop_back();
	return vec.size();
}

val<int32_t> vectorClearAndRefill(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(100));
	vec.push_back(val<int32_t>(200));
	vec.clear();
	vec.push_back(x);
	return vec.front();
}

// --- Pointer element types ---

val<int32_t> vectorOfPtrsReadThrough(val<int32_t*> a, val<int32_t*> b) {
	val<std::vector<int32_t*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	auto first = vec[val<size_t>(0)];
	auto second = vec[val<size_t>(1)];
	return *first + *second;
}

val<size_t> vectorOfPtrsSize(val<int32_t*> a) {
	val<std::vector<int32_t*>> vec;
	vec.push_back(a);
	vec.push_back(a);
	vec.push_back(a);
	return vec.size();
}

val<int32_t> vectorOfPtrsFrontBack(val<int32_t*> a, val<int32_t*> b, val<int32_t*> c) {
	val<std::vector<int32_t*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	vec.push_back(c);
	return *vec.front() + *vec.back();
}

val<int32_t> vectorOfPtrsPopBack(val<int32_t*> a, val<int32_t*> b) {
	val<std::vector<int32_t*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	vec.pop_back();
	return *vec.back();
}

val<double> vectorOfDoublePtrs(val<double*> a, val<double*> b) {
	val<std::vector<double*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	return *vec[val<size_t>(0)] + *vec[val<size_t>(1)];
}

// --- Struct pointer element types ---

val<int32_t> vectorOfStructPtrs(val<Point*> a, val<Point*> b) {
	val<std::vector<Point*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	auto first = vec[val<size_t>(0)];
	auto second = vec[val<size_t>(1)];
	return first.get(&Point::x) + second.get(&Point::y);
}

val<size_t> vectorOfStructPtrsSize(val<Point*> a) {
	val<std::vector<Point*>> vec;
	vec.push_back(a);
	vec.push_back(a);
	return vec.size();
}

val<int32_t> vectorOfStructPtrsFrontBack(val<Point*> a, val<Point*> b, val<Point*> c) {
	val<std::vector<Point*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	vec.push_back(c);
	auto front = vec.front();
	auto back = vec.back();
	return front.get(&Point::x) + back.get(&Point::y);
}

val<int32_t> vectorOfStructPtrsAt(val<Point*> a, val<Point*> b) {
	val<std::vector<Point*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	auto elem = vec.at(val<size_t>(1));
	return elem.get(&Point::x) + elem.get(&Point::y);
}

val<int32_t> vectorOfStructPtrsPopBack(val<Point*> a, val<Point*> b) {
	val<std::vector<Point*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	vec.pop_back();
	auto elem = vec.back();
	return elem.get(&Point::x) + elem.get(&Point::y);
}

val<double> vectorOfPairPtrs(val<Pair*> a, val<Pair*> b) {
	val<std::vector<Pair*>> vec;
	vec.push_back(a);
	vec.push_back(b);
	auto first = vec[val<size_t>(0)];
	auto second = vec[val<size_t>(1)];
	return first.get(&Pair::first) + second.get(&Pair::second);
}

// --- Struct value types (operator[], at, front, back return val<T*> for class types) ---

val<int32_t> vectorOfStructValues(val<int32_t> x, val<int32_t> y) {
	val<std::vector<Point>> vec;
	val<Point> p;
	p.set(&Point::x, x);
	p.set(&Point::y, y);
	vec.push_back(&p);
	auto elem = vec[val<size_t>(0)];
	return elem.get(&Point::x) + elem.get(&Point::y);
}

val<int32_t> vectorOfStructValuesAt(val<int32_t> x, val<int32_t> y) {
	val<std::vector<Point>> vec;
	val<Point> p;
	p.set(&Point::x, x);
	p.set(&Point::y, y);
	vec.push_back(&p);
	auto elem = vec.at(val<size_t>(0));
	return elem.get(&Point::x) + elem.get(&Point::y);
}

val<size_t> vectorOfStructValuesSize(val<int32_t> x) {
	val<std::vector<Point>> vec;
	val<Point> p1;
	p1.set(&Point::x, x);
	p1.set(&Point::y, val<int32_t>(0));
	vec.push_back(&p1);
	val<Point> p2;
	p2.set(&Point::x, val<int32_t>(0));
	p2.set(&Point::y, x);
	vec.push_back(&p2);
	return vec.size();
}

val<int32_t> vectorOfStructValuesFrontBack(val<int32_t> x, val<int32_t> y) {
	val<std::vector<Point>> vec;
	val<Point> p1;
	p1.set(&Point::x, x);
	p1.set(&Point::y, val<int32_t>(0));
	vec.push_back(&p1);
	val<Point> p2;
	p2.set(&Point::x, val<int32_t>(0));
	p2.set(&Point::y, y);
	vec.push_back(&p2);
	return vec.front().get(&Point::x) + vec.back().get(&Point::y);
}

val<int32_t> vectorOfStructValuesClear(val<int32_t> x) {
	val<std::vector<Point>> vec;
	val<Point> p;
	p.set(&Point::x, val<int32_t>(999));
	p.set(&Point::y, val<int32_t>(999));
	vec.push_back(&p);
	vec.clear();
	p.set(&Point::x, x);
	p.set(&Point::y, x);
	vec.push_back(&p);
	auto elem = vec[val<size_t>(0)];
	return elem.get(&Point::x) + elem.get(&Point::y);
}

val<double> vectorOfPairValues(val<double> f, val<double> s) {
	val<std::vector<Pair>> vec;
	val<Pair> p(f, s);
	vec.push_back(&p);
	auto elem = vec[val<size_t>(0)];
	return elem.get(&Pair::first) + elem.get(&Pair::second);
}

val<int32_t> vectorOfStructValuesMultiple(val<int32_t> x) {
	val<std::vector<Point>> vec;
	val<Point> p1;
	p1.set(&Point::x, x);
	p1.set(&Point::y, x + val<int32_t>(1));
	vec.push_back(&p1);
	val<Point> p2;
	p2.set(&Point::x, x + val<int32_t>(2));
	p2.set(&Point::y, x + val<int32_t>(3));
	vec.push_back(&p2);
	auto e0 = vec[val<size_t>(0)];
	auto e1 = vec[val<size_t>(1)];
	return e0.get(&Point::x) + e0.get(&Point::y) + e1.get(&Point::x) + e1.get(&Point::y);
}

// --- Iterator tests ---

val<int32_t> vectorIteratorSum(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.push_back(val<int32_t>(4));
	val<int32_t> sum = val<int32_t>(0);
	auto end_it = vec.end();
	for (auto it = vec.begin(); it != end_it; ++it) {
		sum = sum + *it;
	}
	return sum;
}

val<int32_t> vectorIteratorWrite(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	auto end_it = vec.end();
	for (auto it = vec.begin(); it != end_it; ++it) {
		*it = x;
	}
	return vec[val<size_t>(0)] + vec[val<size_t>(1)] + vec[val<size_t>(2)];
}

val<size_t> vectorIteratorDistance(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.push_back(val<int32_t>(4));
	return vec.end() - vec.begin();
}

val<int32_t> vectorIteratorRandomAccess(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(val<int32_t>(20));
	vec.push_back(x);
	vec.push_back(val<int32_t>(40));
	auto it = vec.begin();
	it += val<size_t>(2);
	return *it;
}

// --- Non-loop iterator coverage (safe for all backends) ---

val<size_t> vectorIteratorEmptyDistance() {
	val<std::vector<int32_t>> vec;
	return vec.end() - vec.begin();
}

val<bool> vectorIteratorEmptyEqual() {
	val<std::vector<int32_t>> vec;
	return vec.begin() == vec.end();
}

val<int32_t> vectorIteratorPlusOperator(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(val<int32_t>(20));
	vec.push_back(val<int32_t>(30));
	vec.push_back(x);
	auto it = vec.begin() + val<size_t>(3);
	return *it;
}

val<int32_t> vectorIteratorMinusOperator(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(val<int32_t>(20));
	vec.push_back(x);
	vec.push_back(val<int32_t>(40));
	auto it = vec.end() - val<size_t>(2);
	return *it;
}

val<int32_t> vectorIteratorMinusEqual(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(x);
	vec.push_back(val<int32_t>(4));
	auto it = vec.end();
	it -= val<size_t>(2);
	return *it;
}

val<int32_t> vectorIteratorPostIncrement(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(99));
	auto it = vec.begin();
	auto prev = it++;
	return *prev + *it;
}

val<int32_t> vectorIteratorPreDecrement(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(7));
	vec.push_back(x);
	auto it = vec.end();
	--it;
	return *it;
}

val<int32_t> vectorIteratorPostDecrement(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(11));
	vec.push_back(x);
	auto it = vec.end();
	auto prev = it--;
	(void) prev;
	--it;
	return *it;
}

val<int32_t> vectorIteratorSubscript(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(10));
	vec.push_back(val<int32_t>(20));
	vec.push_back(x);
	vec.push_back(val<int32_t>(40));
	auto it = vec.begin();
	return it[val<size_t>(2)];
}

val<size_t> vectorIteratorPartialDistance(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	vec.push_back(val<int32_t>(4));
	auto begin = vec.begin();
	auto mid = begin + val<size_t>(3);
	return mid - begin;
}

val<bool> vectorIteratorLess(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	vec.push_back(val<int32_t>(3));
	return vec.begin() < vec.end();
}

val<bool> vectorIteratorLessEqualSelf(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	auto a = vec.begin();
	auto b = vec.begin();
	return a <= b;
}

val<bool> vectorIteratorGreater(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	return vec.end() > vec.begin();
}

val<bool> vectorIteratorGreaterEqual(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	auto a = vec.begin() + val<size_t>(1);
	auto b = vec.begin() + val<size_t>(1);
	return a >= b;
}

val<bool> vectorIteratorNotEqual(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(2));
	return vec.begin() != vec.end();
}

val<int32_t> vectorIteratorWriteSingle(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	vec.push_back(val<int32_t>(0));
	auto it = vec.begin() + val<size_t>(1);
	*it = x;
	return vec[val<size_t>(0)] + vec[val<size_t>(1)] + vec[val<size_t>(2)];
}

val<double> vectorIteratorDouble(val<double> x) {
	val<std::vector<double>> vec;
	vec.push_back(val<double>(1.5));
	vec.push_back(x);
	vec.push_back(val<double>(0.5));
	auto it = vec.begin() + val<size_t>(1);
	return *it;
}

val<int32_t> vectorIteratorBeginIsFront(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(x);
	vec.push_back(val<int32_t>(99));
	return *vec.begin();
}

val<int32_t> vectorIteratorBackViaEnd(val<int32_t> x) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(11));
	vec.push_back(val<int32_t>(22));
	vec.push_back(x);
	auto it = vec.end() - val<size_t>(1);
	return *it;
}

val<int32_t> vectorIteratorStruct(val<int32_t> x, val<int32_t> y) {
	val<std::vector<Point>> vec;
	val<Point> p;
	p.set(&Point::x, x);
	p.set(&Point::y, y);
	vec.push_back(&p);
	// iterator over class T returns val<T*>
	auto it = vec.begin();
	auto elem = *it;
	return elem.get(&Point::x) + elem.get(&Point::y);
}

// Iterator
PROGRAM_TEST("vector/vectorIteratorSum", vectorIteratorSum) {
	REQUIRE(f(1) == 10);
}

PROGRAM_TEST("vector/vectorIteratorWrite", vectorIteratorWrite) {
	REQUIRE(f(7) == 21);
}

PROGRAM_TEST("vector/vectorIteratorDistance", vectorIteratorDistance) {
	REQUIRE(f(0) == 5);
}

PROGRAM_TEST("vector/vectorIteratorRandomAccess", vectorIteratorRandomAccess) {
	REQUIRE(f(99) == 99);
}

PROGRAM_TEST("vector/vectorIteratorEmptyDistance", vectorIteratorEmptyDistance) {
	REQUIRE(f() == 0);
}

PROGRAM_TEST("vector/vectorIteratorEmptyEqual", vectorIteratorEmptyEqual) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorIteratorPlusOperator", vectorIteratorPlusOperator) {
	REQUIRE(f(77) == 77);
}

PROGRAM_TEST("vector/vectorIteratorMinusOperator", vectorIteratorMinusOperator) {
	REQUIRE(f(55) == 55);
}

PROGRAM_TEST("vector/vectorIteratorMinusEqual", vectorIteratorMinusEqual) {
	REQUIRE(f(33) == 33);
}

PROGRAM_TEST("vector/vectorIteratorPostIncrement", vectorIteratorPostIncrement) {
	REQUIRE(f(1) == 100);
}

PROGRAM_TEST("vector/vectorIteratorPreDecrement", vectorIteratorPreDecrement) {
	REQUIRE(f(42) == 42);
}

PROGRAM_TEST("vector/vectorIteratorPostDecrement", vectorIteratorPostDecrement) {
	REQUIRE(f(99) == 11);
}

PROGRAM_TEST("vector/vectorIteratorSubscript", vectorIteratorSubscript) {
	REQUIRE(f(88) == 88);
}

PROGRAM_TEST("vector/vectorIteratorPartialDistance", vectorIteratorPartialDistance) {
	REQUIRE(f(0) == 3);
}

PROGRAM_TEST("vector/vectorIteratorLess", vectorIteratorLess) {
	REQUIRE(f(0) == true);
}

PROGRAM_TEST("vector/vectorIteratorLessEqualSelf", vectorIteratorLessEqualSelf) {
	REQUIRE(f(0) == true);
}

PROGRAM_TEST("vector/vectorIteratorGreater", vectorIteratorGreater) {
	REQUIRE(f(0) == true);
}

PROGRAM_TEST("vector/vectorIteratorGreaterEqual", vectorIteratorGreaterEqual) {
	REQUIRE(f(0) == true);
}

PROGRAM_TEST("vector/vectorIteratorNotEqual", vectorIteratorNotEqual) {
	REQUIRE(f(0) == true);
}

PROGRAM_TEST("vector/vectorIteratorWriteSingle", vectorIteratorWriteSingle) {
	REQUIRE(f(5) == 5);
}

PROGRAM_TEST("vector/vectorIteratorDouble", vectorIteratorDouble) {
	REQUIRE(f(2.25) == Catch::Approx(2.25));
}

PROGRAM_TEST("vector/vectorIteratorBeginIsFront", vectorIteratorBeginIsFront) {
	REQUIRE(f(13) == 13);
}

PROGRAM_TEST("vector/vectorIteratorBackViaEnd", vectorIteratorBackViaEnd) {
	REQUIRE(f(77) == 77);
}

PROGRAM_TEST("vector/vectorIteratorStruct", vectorIteratorStruct) {
	REQUIRE(f(10, 20) == 30);
}

// Element access (fundamental)
PROGRAM_TEST("vector/vectorPushBackAndRead", vectorPushBackAndRead) {
	REQUIRE(f(10) == 52);
}

PROGRAM_TEST("vector/vectorAt", vectorAt) {
	REQUIRE(f(77) == 77);
}

PROGRAM_TEST("vector/vectorFrontBack", vectorFrontBack) {
	REQUIRE(f(20) == 40);
}

PROGRAM_TEST("vector/vectorDataPtr", vectorDataPtr) {
	REQUIRE(f(5) == 115);
}

// Capacity
PROGRAM_TEST("vector/vectorEmpty", vectorEmpty) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorNotEmptyAfterPush", vectorNotEmptyAfterPush) {
	REQUIRE(f() == 1);
}

PROGRAM_TEST("vector/vectorEmptyAfterClear", vectorEmptyAfterClear) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorSize", vectorSize) {
	REQUIRE(f(1) == 3);
}

PROGRAM_TEST("vector/vectorReserveCapacity", vectorReserveCapacity) {
	REQUIRE(f() == true);
}

// Modifiers
PROGRAM_TEST("vector/vectorClear", vectorClear) {
	REQUIRE(f(7) == 99);
}

PROGRAM_TEST("vector/vectorPopBack", vectorPopBack) {
	REQUIRE(f() == 2);
}

PROGRAM_TEST("vector/vectorResizeGrow", vectorResizeGrow) {
	REQUIRE(f() == 5);
}

PROGRAM_TEST("vector/vectorResizeGrowReadsDefault", vectorResizeGrowReadsDefault) {
	REQUIRE(f() == 0);
}

PROGRAM_TEST("vector/vectorResizeShrink", vectorResizeShrink) {
	REQUIRE(f() == 2);
}

PROGRAM_TEST("vector/vectorResizeWithValue", vectorResizeWithValue) {
	REQUIRE(f(7) == 21);
}

// Ownership & interop
PROGRAM_TEST("vector/vectorReturnPtr", vectorReturnPtr) {
	auto* vec = f(42);
	REQUIRE(vec->size() == 2);
	REQUIRE((*vec)[0] == 42);
	REQUIRE((*vec)[1] == 100);
	delete vec;
}

PROGRAM_TEST("vector/vectorFromPtr", vectorFromPtr) {
	auto vec = std::vector<int32_t> {5, 15};
	REQUIRE(f(&vec) == 20);
}

// Assignment
PROGRAM_TEST("vector/vectorAssign", vectorAssign) {
	REQUIRE(f(10) == 30);
}

PROGRAM_TEST("vector/vectorAssignElement", vectorAssignElement) {
	REQUIRE(f(77) == 77);
}

PROGRAM_TEST("vector/vectorAssignOverwrite", vectorAssignOverwrite) {
	REQUIRE(f(42) == 42);
}

PROGRAM_TEST("vector/vectorAssignDouble", vectorAssignDouble) {
	REQUIRE(f(1.5) == Catch::Approx(4.0));
}

PROGRAM_TEST("vector/vectorAssignFront", vectorAssignFront) {
	REQUIRE(f(99) == 99);
}

PROGRAM_TEST("vector/vectorAssignBack", vectorAssignBack) {
	REQUIRE(f(99) == 99);
}

PROGRAM_TEST("vector/vectorAssignViaData", vectorAssignViaData) {
	REQUIRE(f(10) == 33);
}

PROGRAM_TEST("vector/vectorAssignInt8", vectorAssignInt8) {
	REQUIRE(f(static_cast<int8_t>(42)) == 42);
}

PROGRAM_TEST("vector/vectorAssignInt64", vectorAssignInt64) {
	REQUIRE(f(1234567890123LL) == 1234567890123LL);
}

PROGRAM_TEST("vector/vectorAssignFloat", vectorAssignFloat) {
	REQUIRE(f(2.5f) == Catch::Approx(2.5f));
}

PROGRAM_TEST("vector/vectorShrinkToFitActual", vectorShrinkToFitActual) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorEqualsFalse", vectorEqualsFalse) {
	REQUIRE(f() == false);
}

PROGRAM_TEST("vector/vectorEqualsDifferentSize", vectorEqualsDifferentSize) {
	REQUIRE(f() == false);
}

PROGRAM_TEST("vector/vectorSwapPtrs", vectorSwapPtrs) {
	int32_t a = 10, b = 20;
	REQUIRE(f(&a, &b) == 30);
}

PROGRAM_TEST("vector/vectorReserveZero", vectorReserveZero) {
	REQUIRE(f() == 0);
}

PROGRAM_TEST("vector/vectorResizeZero", vectorResizeZero) {
	REQUIRE(f() == 0);
}

// Optimized capacity
PROGRAM_TEST("vector/vectorSizeAfterPushPop", vectorSizeAfterPushPop) {
	REQUIRE(f() == 2);
}

PROGRAM_TEST("vector/vectorCapacityAfterReserve", vectorCapacityAfterReserve) {
	REQUIRE(f() == true);
}

// New methods
PROGRAM_TEST("vector/vectorMaxSize", vectorMaxSize) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorShrinkToFit", vectorShrinkToFit) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("vector/vectorSwap", vectorSwap) {
	REQUIRE(f(5) == 105);
}

PROGRAM_TEST("vector/vectorEquals", vectorEquals) {
	REQUIRE(f() == true);
}

// Fundamental element types
PROGRAM_TEST("vector/vectorDouble", vectorDouble) {
	REQUIRE(f(1.0) == Catch::Approx(4.14));
}

PROGRAM_TEST("vector/vectorInt64", vectorInt64) {
	REQUIRE(f(42LL) == 1000000000042LL);
}

PROGRAM_TEST("vector/vectorFloat", vectorFloat) {
	REQUIRE(f(1.5f) == Catch::Approx(4.0f));
}

PROGRAM_TEST("vector/vectorInt8", vectorInt8) {
	REQUIRE(f(static_cast<int8_t>(5)) == 15);
}

// Combined operations
PROGRAM_TEST("vector/vectorBuildAndSum", vectorBuildAndSum) {
	REQUIRE(f(10) == 46);
}

PROGRAM_TEST("vector/vectorPopToEmpty", vectorPopToEmpty) {
	REQUIRE(f() == 0);
}

PROGRAM_TEST("vector/vectorClearAndRefill", vectorClearAndRefill) {
	REQUIRE(f(55) == 55);
}

// Pointer element types
PROGRAM_TEST("vector/vectorOfPtrsReadThrough", vectorOfPtrsReadThrough) {
	int32_t a = 10, b = 20;
	REQUIRE(f(&a, &b) == 30);
}

PROGRAM_TEST("vector/vectorOfPtrsSize", vectorOfPtrsSize) {
	int32_t a = 1;
	REQUIRE(f(&a) == 3);
}

PROGRAM_TEST("vector/vectorOfPtrsFrontBack", vectorOfPtrsFrontBack) {
	int32_t a = 10, b = 20, c = 30;
	REQUIRE(f(&a, &b, &c) == 40);
}

PROGRAM_TEST("vector/vectorOfPtrsPopBack", vectorOfPtrsPopBack) {
	int32_t a = 100, b = 200;
	REQUIRE(f(&a, &b) == 100);
}

PROGRAM_TEST("vector/vectorOfDoublePtrs", vectorOfDoublePtrs) {
	double a = 1.5, b = 2.5;
	REQUIRE(f(&a, &b) == Catch::Approx(4.0));
}

// Struct pointer element types
PROGRAM_TEST("vector/vectorOfStructPtrs", vectorOfStructPtrs) {
	Point a = {10, 20}, b = {30, 40};
	REQUIRE(f(&a, &b) == 50);
}

PROGRAM_TEST("vector/vectorOfStructPtrsSize", vectorOfStructPtrsSize) {
	Point a = {1, 2};
	REQUIRE(f(&a) == 2);
}

PROGRAM_TEST("vector/vectorOfStructPtrsFrontBack", vectorOfStructPtrsFrontBack) {
	Point a = {10, 20}, b = {30, 40}, c = {50, 60};
	REQUIRE(f(&a, &b, &c) == 70);
}

PROGRAM_TEST("vector/vectorOfStructPtrsAt", vectorOfStructPtrsAt) {
	Point a = {1, 2}, b = {30, 40};
	REQUIRE(f(&a, &b) == 70);
}

PROGRAM_TEST("vector/vectorOfStructPtrsPopBack", vectorOfStructPtrsPopBack) {
	Point a = {10, 20}, b = {30, 40};
	REQUIRE(f(&a, &b) == 30);
}

PROGRAM_TEST("vector/vectorOfPairPtrs", vectorOfPairPtrs) {
	Pair a = {1.5, 2.5}, b = {3.5, 4.5};
	REQUIRE(f(&a, &b) == Catch::Approx(6.0));
}

// Struct value element types
PROGRAM_TEST("vector/vectorOfStructValues", vectorOfStructValues) {
	REQUIRE(f(10, 20) == 30);
}

PROGRAM_TEST("vector/vectorOfStructValuesAt", vectorOfStructValuesAt) {
	REQUIRE(f(10, 20) == 30);
}

PROGRAM_TEST("vector/vectorOfStructValuesSize", vectorOfStructValuesSize) {
	REQUIRE(f(5) == 2);
}

PROGRAM_TEST("vector/vectorOfStructValuesFrontBack", vectorOfStructValuesFrontBack) {
	REQUIRE(f(10, 20) == 30);
}

PROGRAM_TEST("vector/vectorOfStructValuesClear", vectorOfStructValuesClear) {
	REQUIRE(f(7) == 14);
}

PROGRAM_TEST("vector/vectorOfPairValues", vectorOfPairValues) {
	REQUIRE(f(1.5, 2.5) == Catch::Approx(4.0));
}

PROGRAM_TEST("vector/vectorOfStructValuesMultiple", vectorOfStructValuesMultiple) {
	// x=10: 10+11+12+13 = 46
	REQUIRE(f(10) == 46);
}

val<int32_t> vectorAtOutOfRange(val<size_t> idx) {
	val<std::vector<int32_t>> vec;
	vec.push_back(val<int32_t>(1));
	vec.push_back(val<int32_t>(2));
	return vec.at(idx);
}

PROGRAM_TEST("vector/vectorAtOutOfRange", vectorAtOutOfRange) {
	REQUIRE(f(0) == 1);
	REQUIRE(f(1) == 2);
	REQUIRE_THROWS_AS(f(5), std::out_of_range);
}

// --- Who deletes a vector, on the normal path and when a call throws ---

namespace {

/// An element that records its destruction, and with that the one of the vector it is in.
struct Tracked {
	int32_t id = 0;

	Tracked() : Tracked(0) {
	}
	explicit Tracked(int32_t id) : id(id) {
		++alive;
	}
	Tracked(const Tracked& other) : Tracked(other.id) {
	}
	Tracked& operator=(const Tracked&) = default;
	~Tracked() {
		--alive;
		destroyed.push_back(id);
	}

	static inline int32_t alive = 0;
	static inline std::vector<int32_t> destroyed;
};

using TrackedVector = std::vector<Tracked>;

void throwIf(bool fails) {
	if (fails) {
		throw std::runtime_error("expected");
	}
}

/// A vector with one element, which the caller owns.
TrackedVector* newTracked(int32_t id) {
	auto vector = std::make_unique<TrackedVector>();
	vector->reserve(1);
	vector->emplace_back(id);
	return vector.release();
}

val<TrackedVector> tracked(val<int32_t> id) {
	return val<TrackedVector>(invoke(newTracked, id));
}

val<int32_t> idOf(val<TrackedVector>& vector) {
	return vector[val<size_t>(0)].get(&Tracked::id);
}

/// Checks that @p call destroys the vectors with these ids, each once and in this order, and leaves no other behind.
template <typename Call>
void checkDestroys(const std::vector<int32_t>& ids, Call call) {
	const auto aliveBefore = Tracked::alive;
	Tracked::destroyed.clear();
	call();
	CHECK(Tracked::alive == aliveBefore);
	CHECK(Tracked::destroyed == ids);
}

val<int32_t> vectorsInReverseOrder(val<bool> fails) {
	auto first = tracked(1);
	auto second = tracked(2);
	auto third = tracked(3);
	invoke(throwIf, fails);
	return idOf(first) * 100 + idOf(second) * 10 + idOf(third);
}

val<size_t> vectorDefaultConstructed(val<bool> fails) {
	val<Tracked> element(7);
	val<TrackedVector> vec;
	vec.push_back(&element);
	invoke(throwIf, fails);
	return vec.size();
}

val<int32_t> vectorThrowsInConstruction(val<bool> fails) {
	auto first = tracked(1);
	val<TrackedVector> second(invoke(
	    +[](bool fails) {
		    throwIf(fails);
		    return newTracked(2);
	    },
	    fails));
	return idOf(first) + idOf(second);
}

val<bool> vectorFromNull(val<TrackedVector*> pointer, val<bool> fails) {
	val<TrackedVector> vec(pointer);
	invoke(throwIf, fails);
	return vec.release() == nullptr;
}

} // namespace

PROGRAM_TEST("vector/vectorsInReverseOrder", vectorsInReverseOrder) {
	checkDestroys({3, 2, 1}, [&] { CHECK(f(false) == 123); });
	checkDestroys({3, 2, 1}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorDefaultConstructed", vectorDefaultConstructed) {
	// the copy in the vector, then the element
	checkDestroys({7, 7}, [&] { CHECK(f(false) == 1); });
	checkDestroys({7, 7}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorThrowsInConstruction", vectorThrowsInConstruction) {
	checkDestroys({2, 1}, [&] { CHECK(f(false) == 3); });
	checkDestroys({1}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorFromNull", vectorFromNull) {
	checkDestroys({}, [&] { CHECK(f(nullptr, false)); });
	checkDestroys({}, [&] { CHECK_THROWS_AS(f(nullptr, true), std::runtime_error); });
}

namespace {

val<int32_t> vectorCopyAssigned(val<bool> fails) {
	auto target = tracked(1);
	auto between = tracked(2);
	auto source = tracked(3);
	const auto& constant = source;
	target = constant;
	source[val<size_t>(0)].set(&Tracked::id, 4);
	invoke(throwIf, fails);
	return idOf(target) * 100 + idOf(between) * 10 + idOf(source);
}

val<int32_t> vectorMoveAssigned(val<bool> fails) {
	auto target = tracked(1);
	auto between = tracked(2);
	auto source = tracked(3);
	target = std::move(source);
	invoke(throwIf, fails);
	return idOf(target) * 100 + idOf(between) * 10 + static_cast<val<int32_t>>(source.size());
}

val<int32_t> vectorAssignedToItself(val<bool> fails) {
	auto vec = tracked(1);
	auto& same = vec;
	vec = same;
	invoke(throwIf, fails);
	return idOf(vec);
}

val<int32_t> vectorCopied(val<bool> fails) {
	auto vec = tracked(1);
	auto copy = vec;
	copy[val<size_t>(0)].set(&Tracked::id, 2);
	invoke(throwIf, fails);
	return idOf(vec) * 10 + idOf(copy);
}

val<int32_t> vectorMoved(val<bool> fails) {
	auto source = tracked(1);
	auto between = tracked(2);
	auto target = std::move(source);
	invoke(throwIf, fails);
	return idOf(target) * 10 + idOf(between);
}

val<TrackedVector> largerOf(val<int32_t> x, val<int32_t> y) {
	auto first = tracked(x);
	auto second = tracked(y);
	if (x > y) {
		return first;
	}
	return second;
}

val<int32_t> vectorReturnedFromBranch(val<int32_t> x, val<int32_t> y, val<bool> fails) {
	auto larger = largerOf(x, y);
	invoke(throwIf, fails);
	return idOf(larger);
}

} // namespace

PROGRAM_TEST("vector/vectorCopyAssigned", vectorCopyAssigned) {
	// (the assignment overwrites the element of the target, whose id is that of the source then)
	checkDestroys({4, 2, 3}, [&] { CHECK(f(false) == 324); });
	checkDestroys({4, 2, 3}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorMoveAssigned", vectorMoveAssigned) {
	// the assignment destroys the element of the target and leaves the source empty
	checkDestroys({1, 2, 3}, [&] { CHECK(f(false) == 320); });
	checkDestroys({1, 2, 3}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorAssignedToItself", vectorAssignedToItself) {
	checkDestroys({1}, [&] { CHECK(f(false) == 1); });
	checkDestroys({1}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorCopied", vectorCopied) {
	checkDestroys({2, 1}, [&] { CHECK(f(false) == 12); });
	checkDestroys({2, 1}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorMoved", vectorMoved) {
	checkDestroys({1, 2}, [&] { CHECK(f(false) == 12); });
	checkDestroys({1, 2}, [&] { CHECK_THROWS_AS(f(true), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorReturnedFromBranch", vectorReturnedFromBranch) {
	checkDestroys({3, 8}, [&] { CHECK(f(3, 8, false) == 8); });
	checkDestroys({3, 8}, [&] { CHECK(f(8, 3, false) == 8); });
	checkDestroys({3, 8}, [&] { CHECK_THROWS_AS(f(3, 8, true), std::runtime_error); });
	checkDestroys({3, 8}, [&] { CHECK_THROWS_AS(f(8, 3, true), std::runtime_error); });
}

namespace {

void vectorReleasedInBranch(val<TrackedVector**> out, val<bool> release, val<bool> fails) {
	auto vec = tracked(1);
	if (release) {
		*out = vec.release();
	}
	invoke(throwIf, fails);
}

val<int32_t> vectorAfterRelease(val<TrackedVector**> out, val<bool> fails) {
	auto vec = tracked(1);
	*out = vec.release();
	auto other = tracked(2);
	vec = other;
	invoke(throwIf, fails);
	return idOf(vec);
}

} // namespace

PROGRAM_TEST("vector/vectorReleasedInBranch", vectorReleasedInBranch) {
	for (const bool fails : {false, true}) {
		const auto call = [&](TrackedVector** out, bool release) {
			if (fails) {
				CHECK_THROWS_AS(f(out, release, true), std::runtime_error);
			} else {
				f(out, release, false);
			}
		};
		TrackedVector* released = nullptr;
		checkDestroys({1}, [&] { call(&released, false); });
		CHECK(released == nullptr);
		checkDestroys({1}, [&] {
			call(&released, true);
			CHECK(Tracked::destroyed.empty());
			delete released;
		});
	}
}

PROGRAM_TEST("vector/vectorAfterRelease", vectorAfterRelease) {
	for (const bool fails : {false, true}) {
		TrackedVector* out = nullptr;
		checkDestroys({2, 2, 1}, [&] {
			if (fails) {
				CHECK_THROWS_AS(f(&out, true), std::runtime_error);
			} else {
				CHECK(f(&out, false) == 2);
			}
			delete out;
		});
	}
}

namespace {

val<int32_t> vectorInLoop(val<int32_t> n, val<int32_t> failing) {
	auto outer = tracked(100);
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		auto current = tracked(i);
		invoke(throwIf, i == failing);
		sum = sum + idOf(current);
	}
	return sum + idOf(outer);
}

template <bool moves>
val<int32_t> vectorCarriedByLoop(val<int32_t> n, val<int32_t> failing) {
	auto last = tracked(0);
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		auto current = tracked(i + 1);
		if (i % 2 == 0) {
			if constexpr (moves) {
				last = std::move(current);
			} else {
				last = current;
			}
		}
		invoke(throwIf, i == failing);
	}
	return idOf(last);
}

val<int32_t> vectorLeftByExit(val<int32_t> breakAt, val<int32_t> returnAt) {
	auto outer = tracked(100);
	For(val<int32_t>(0), val<int32_t>(3), [&](val<int32_t> i) {
		auto current = tracked(i);
		If(i == breakAt, [] { Break(); });
		If(i == returnAt, [] { Return(val<int32_t>(-1)); });
	});
	return idOf(outer);
}

} // namespace

PROGRAM_TEST("vector/vectorInLoop", vectorInLoop) {
	checkDestroys({0, 1, 2, 100}, [&] { CHECK(f(3, 3) == 103); });
	checkDestroys({0, 1, 100}, [&] { CHECK_THROWS_AS(f(3, 1), std::runtime_error); });
}

// The orders of destruction are those of the same loops with a std::vector.
PROGRAM_TEST("vector/vectorCopiedInLoop", vectorCarriedByLoop<false>) {
	checkDestroys({0}, [&] { CHECK(f(0, 0) == 0); });
	checkDestroys({1, 2, 3, 3}, [&] { CHECK(f(3, 3) == 3); });
	checkDestroys({1, 1}, [&] { CHECK_THROWS_AS(f(3, 0), std::runtime_error); });
	checkDestroys({1, 2, 1}, [&] { CHECK_THROWS_AS(f(3, 1), std::runtime_error); });
}

PROGRAM_TEST("vector/vectorMovedInLoop", vectorCarriedByLoop<true>) {
	checkDestroys({0}, [&] { CHECK(f(0, 0) == 0); });
	checkDestroys({0, 2, 1, 3}, [&] { CHECK(f(3, 3) == 3); });
	checkDestroys({0, 1}, [&] { CHECK_THROWS_AS(f(3, 0), std::runtime_error); });
	checkDestroys({0, 2, 1}, [&] { CHECK_THROWS_AS(f(3, 1), std::runtime_error); });
}

// Break() and Return() destroy the owned values that they leave, as native control flow does.
PROGRAM_TEST("vector/vectorLeftByExit", vectorLeftByExit) {
	checkDestroys({0, 1, 2, 100}, [&] { CHECK(f(9, 9) == 100); });
	checkDestroys({0, 1, 100}, [&] { CHECK(f(1, 9) == 100); });
	checkDestroys({0, 1, 100}, [&] { CHECK(f(9, 1) == -1); });
}

} // namespace nautilus::engine
