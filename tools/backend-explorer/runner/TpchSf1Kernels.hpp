#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

/// TPC-H at scale factor 1 as the backend explorer's workload: eight kernels shaped like the fused pipelines
/// nautilus-duck compiles for TPC-H (scan, filter, join probe, grouped aggregation), over columnar SF 1 tables
/// generated in memory with a fixed seed. The distributions follow dbgen's closely enough for the selectivities and
/// group counts to match (6,001,215-ish lineitems, 1.5 M orders, 200 K parts, 10 K suppliers, 150 K customers);
/// strings are dictionary codes, decimals are int64 hundredths, dates are days since 1970-01-01.
///
/// Join build sides are built natively, as nautilus-duck builds them in pipelines of their own: open-addressing tables
/// (linear probing, key 0 = empty) or dense arrays indexed by key where the key range is small. Each kernel reads
/// its columns through a context array of pointers, so a pipeline with many inputs stays a two-argument function.
/// In nautilus-duck a query's kernels are compiled once and each runs once per query execution, over the whole input.
namespace nautilus::engine::benchmark::tpch {

namespace days {
constexpr int32_t D1992_01_01 = 8035;
constexpr int32_t D1994_01_01 = 8766;
constexpr int32_t D1995_01_01 = 9131;
constexpr int32_t D1995_03_15 = 9204;
constexpr int32_t D1995_06_17 = 9298;
constexpr int32_t D1995_09_01 = 9374;
constexpr int32_t D1995_10_01 = 9404;
constexpr int32_t D1998_08_02 = 10440;
constexpr int32_t D1998_09_02 = 10471;
} // namespace days

/// An open-addressing table built natively: `keys[slot]` (0 = empty) and a payload per slot.
struct HashTable {
	std::vector<int64_t> keys;
	std::vector<int64_t> payloads;
	uint64_t mask = 0;
	static uint64_t slotOf(int64_t key, uint64_t mask) {
		return ((static_cast<uint64_t>(key) * 0x9e3779b97f4a7c15ULL) >> 40) & mask;
	}
	HashTable(size_t entries) {
		size_t size = 1024;
		while (size < 2 * entries) {
			size *= 2;
		}
		keys.assign(size, 0);
		payloads.assign(size, 0);
		mask = size - 1;
	}
	void insert(int64_t key, int64_t payload) {
		uint64_t slot = slotOf(key, mask);
		while (keys[slot] != 0) {
			slot = (slot + 1) & mask;
		}
		keys[slot] = key;
		payloads[slot] = payload;
	}
};

struct Sf1Data {
	// lineitem
	std::vector<int64_t> lOrderKey, lQuantity, lExtendedPrice, lDiscount, lTax;
	std::vector<int32_t> lPartKey, lSuppKey, lShipDate, lCommitDate, lReceiptDate;
	std::vector<int8_t> lReturnFlag, lLineStatus, lShipMode, lShipInstruct;
	// orders
	std::vector<int64_t> oOrderKey;
	std::vector<int32_t> oCustKey, oOrderDate;
	std::vector<int8_t> oOrderPriority;
	// part (index = partkey), supplier (index = suppkey), customer (index = custkey)
	std::vector<int8_t> pBrand, pContainer, pSize, pPromo, pGreen;
	std::vector<int8_t> sNation;
	std::vector<int8_t> cMktSegment;
	// partsupp
	std::vector<int64_t> psSupplyCost; // per (part, i), i < 4
	size_t lineitems() const {
		return lOrderKey.size();
	}
};

constexpr int32_t PARTS = 200000;
constexpr int32_t SUPPLIERS = 10000;
constexpr int32_t CUSTOMERS = 150000;
constexpr int32_t ORDERS = 1500000;

inline int64_t retailPrice(int64_t partKey) { // dbgen's formula, in hundredths
	return 90000 + ((partKey / 10) % 20001) + 100 * (partKey % 1000);
}
inline int32_t partSuppKey(int32_t partKey, int32_t i) { // dbgen's supplier of the i-th partsupp row of a part
	return static_cast<int32_t>((partKey + (i * (SUPPLIERS / 4 + (partKey - 1) / SUPPLIERS))) % SUPPLIERS + 1);
}

inline std::shared_ptr<const Sf1Data> generateSf1() {
	auto d = std::make_shared<Sf1Data>();
	std::mt19937_64 rng(19920101);
	auto uniform = [&rng](int64_t lo, int64_t hi) {
		return lo + static_cast<int64_t>(rng() % uint64_t(hi - lo + 1));
	};

	d->pBrand.resize(PARTS + 1);
	d->pContainer.resize(PARTS + 1);
	d->pSize.resize(PARTS + 1);
	d->pPromo.resize(PARTS + 1);
	d->pGreen.resize(PARTS + 1);
	for (int32_t p = 1; p <= PARTS; ++p) {
		d->pBrand[p] = static_cast<int8_t>(uniform(0, 24));     // Brand#MN: (M-1)*5 + (N-1)
		d->pContainer[p] = static_cast<int8_t>(uniform(0, 39)); // SM {0..3}, MED {4..7}, LG {8..11}, ...
		d->pSize[p] = static_cast<int8_t>(uniform(1, 50));
		d->pPromo[p] = uniform(0, 5) == 0; // p_type like 'PROMO%': 1 of 6 type prefixes
		d->pGreen[p] = uniform(0, 91) < 5; // p_name like '%green%': 5 of 92 colors in a name
	}
	d->sNation.resize(SUPPLIERS + 1);
	for (int32_t s = 1; s <= SUPPLIERS; ++s) {
		d->sNation[s] = static_cast<int8_t>(uniform(0, 24));
	}
	d->cMktSegment.resize(CUSTOMERS + 1);
	for (int32_t c = 1; c <= CUSTOMERS; ++c) {
		d->cMktSegment[c] = static_cast<int8_t>(uniform(0, 4)); // 1 = BUILDING
	}
	d->psSupplyCost.resize(size_t(PARTS + 1) * 4);
	for (size_t i = 4; i < d->psSupplyCost.size(); ++i) {
		d->psSupplyCost[i] = uniform(100, 100000);
	}

	d->oOrderKey.resize(ORDERS);
	d->oCustKey.resize(ORDERS);
	d->oOrderDate.resize(ORDERS);
	d->oOrderPriority.resize(ORDERS);
	const size_t expectedLines = 6001215;
	for (auto* v : {&d->lOrderKey, &d->lQuantity, &d->lExtendedPrice, &d->lDiscount, &d->lTax}) {
		v->reserve(expectedLines);
	}
	for (auto* v : {&d->lPartKey, &d->lSuppKey, &d->lShipDate, &d->lCommitDate, &d->lReceiptDate}) {
		v->reserve(expectedLines);
	}
	for (auto* v : {&d->lReturnFlag, &d->lLineStatus, &d->lShipMode, &d->lShipInstruct}) {
		v->reserve(expectedLines);
	}
	for (int32_t o = 0; o < ORDERS; ++o) {
		const int64_t orderKey = ((int64_t(o) >> 3) << 5) + (o & 7) + 1; // dbgen's sparse keys: 8 of every 32
		const int32_t orderDate = static_cast<int32_t>(uniform(days::D1992_01_01, days::D1998_08_02));
		d->oOrderKey[o] = orderKey;
		d->oCustKey[o] = static_cast<int32_t>(uniform(1, CUSTOMERS));
		d->oOrderDate[o] = orderDate;
		d->oOrderPriority[o] = static_cast<int8_t>(uniform(0, 4)); // 0 = 1-URGENT, 1 = 2-HIGH
		const int64_t lines = uniform(1, 7);
		for (int64_t l = 0; l < lines; ++l) {
			const int32_t partKey = static_cast<int32_t>(uniform(1, PARTS));
			const int64_t quantity = uniform(1, 50);
			const int32_t shipDate = orderDate + static_cast<int32_t>(uniform(1, 121));
			const int32_t receiptDate = shipDate + static_cast<int32_t>(uniform(1, 30));
			d->lOrderKey.push_back(orderKey);
			d->lPartKey.push_back(partKey);
			d->lSuppKey.push_back(partSuppKey(partKey, static_cast<int32_t>(uniform(0, 3))));
			d->lQuantity.push_back(quantity * 100);
			d->lExtendedPrice.push_back(quantity * retailPrice(partKey));
			d->lDiscount.push_back(uniform(0, 10));
			d->lTax.push_back(uniform(0, 8));
			d->lShipDate.push_back(shipDate);
			d->lCommitDate.push_back(orderDate + static_cast<int32_t>(uniform(30, 90)));
			d->lReceiptDate.push_back(receiptDate);
			// R / A for lines received by 1995-06-17, N after; O for lines shipped after it, F before
			d->lReturnFlag.push_back(static_cast<int8_t>(receiptDate <= days::D1995_06_17 ? uniform(0, 1) : 2));
			d->lLineStatus.push_back(static_cast<int8_t>(shipDate > days::D1995_06_17 ? 1 : 0));
			d->lShipMode.push_back(static_cast<int8_t>(uniform(0, 6)));     // 0 AIR, 1 REG AIR, 2 MAIL, 3 SHIP
			d->lShipInstruct.push_back(static_cast<int8_t>(uniform(0, 3))); // 0 = DELIVER IN PERSON
		}
	}
	return d;
}

/// Column `i` of a kernel's context array.
template <typename T>
inline val<T*> column(val<void**> ctx, int64_t i) {
	val<void*> p = *(ctx + val<int64_t>(i));
	return static_cast<val<T*>>(p);
}

inline val<int64_t> widen(val<int8_t> v) {
	return static_cast<val<int64_t>>(v);
}
inline val<int64_t> widen(val<int32_t> v) {
	return static_cast<val<int64_t>>(v);
}

/// The slot after the probe for `key` in a native HashTable (keys, mask): its index if found, -1 otherwise.
inline val<int64_t> probe(val<int64_t*> keys, val<uint64_t> mask, val<int64_t> key) {
	val<uint64_t> slot = ((static_cast<val<uint64_t>>(key) * (uint64_t) 0x9e3779b97f4a7c15ULL) >> (uint64_t) 40) & mask;
	val<int64_t> found = -1;
	val<int64_t> candidate = keys[slot];
	while (candidate != 0) {
		if (candidate == key) {
			found = static_cast<val<int64_t>>(slot);
			break;
		}
		slot = (slot + (uint64_t) 1) & mask;
		candidate = keys[slot];
	}
	return found;
}

// --- Q1: scan + filter + grouped aggregation into 6 dense groups (returnflag, linestatus) ---------------------------
// ctx: shipdate, returnflag, linestatus, quantity, extendedprice, discount, tax, agg (int64[6 * 5])
inline val<int64_t> sf1Q1(val<void**> ctx, val<int64_t> n) {
	auto shipDate = column<int32_t>(ctx, 0);
	auto returnFlag = column<int8_t>(ctx, 1);
	auto lineStatus = column<int8_t>(ctx, 2);
	auto quantity = column<int64_t>(ctx, 3);
	auto price = column<int64_t>(ctx, 4);
	auto discount = column<int64_t>(ctx, 5);
	auto tax = column<int64_t>(ctx, 6);
	auto agg = column<int64_t>(ctx, 7);
	for (val<int64_t> g = 0; g < 30; g = g + 1) {
		agg[g] = (int64_t) 0;
	}
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> sd = shipDate[i];
		if (sd <= days::D1998_09_02) {
			val<int64_t> group = (widen(val<int8_t>(returnFlag[i])) * 2 + widen(val<int8_t>(lineStatus[i]))) * 5;
			val<int64_t> p = price[i];
			val<int64_t> disc = discount[i];
			val<int64_t> discPrice = p * (100 - disc);
			val<int64_t> t = tax[i];
			val<int64_t> q = quantity[i];
			agg[group] = val<int64_t>(agg[group]) + q;
			agg[group + 1] = val<int64_t>(agg[group + 1]) + p;
			agg[group + 2] = val<int64_t>(agg[group + 2]) + discPrice;
			agg[group + 3] = val<int64_t>(agg[group + 3]) + discPrice * (100 + t);
			agg[group + 4] = val<int64_t>(agg[group + 4]) + 1;
		}
	}
	val<int64_t> checksum = 0;
	for (val<int64_t> g = 0; g < 30; g = g + 1) {
		val<int64_t> v = agg[g];
		checksum = checksum * 31 + v;
	}
	return checksum;
}

// --- Q3: probe qualifying orders (customer segment + date, built natively), revenue per order --------------------
// ctx: shipdate, orderkey, extendedprice, discount, htKeys, htPayloads (dense order index), agg (int64[orders]), mask
inline val<int64_t> sf1Q3(val<void**> ctx, val<int64_t> n, val<int64_t> groups) {
	auto shipDate = column<int32_t>(ctx, 0);
	auto orderKey = column<int64_t>(ctx, 1);
	auto price = column<int64_t>(ctx, 2);
	auto discount = column<int64_t>(ctx, 3);
	auto htKeys = column<int64_t>(ctx, 4);
	auto htPayloads = column<int64_t>(ctx, 5);
	auto agg = column<int64_t>(ctx, 6);
	val<uint64_t> mask = static_cast<val<uint64_t>>(val<int64_t>(*column<int64_t>(ctx, 7)));
	for (val<int64_t> g = 0; g < groups; g = g + 1) {
		agg[g] = (int64_t) 0;
	}
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> sd = shipDate[i];
		if (sd > days::D1995_03_15) {
			val<int64_t> slot = probe(htKeys, mask, orderKey[i]);
			if (slot >= 0) {
				val<int64_t> g = htPayloads[slot];
				val<int64_t> p = price[i];
				val<int64_t> disc = discount[i];
				agg[g] = val<int64_t>(agg[g]) + p * (100 - disc);
			}
		}
	}
	val<int64_t> total = 0;
	val<int64_t> best = 0;
	val<int64_t> nonEmpty = 0;
	for (val<int64_t> g = 0; g < groups; g = g + 1) {
		val<int64_t> v = agg[g];
		total = total + v;
		if (v > best) {
			best = v;
		}
		if (v != 0) {
			nonEmpty = nonEmpty + 1;
		}
	}
	return total ^ (best * 1000003) ^ (nonEmpty << 40);
}

// --- Q6: scan + conjunctive filter + sum -------------------------------------------------------------------------
// ctx: shipdate, discount, quantity, extendedprice
inline val<int64_t> sf1Q6(val<void**> ctx, val<int64_t> n) {
	auto shipDate = column<int32_t>(ctx, 0);
	auto discount = column<int64_t>(ctx, 1);
	auto quantity = column<int64_t>(ctx, 2);
	auto price = column<int64_t>(ctx, 3);
	val<int64_t> revenue = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> sd = shipDate[i];
		val<int64_t> disc = discount[i];
		val<int64_t> q = quantity[i];
		if (sd >= days::D1994_01_01 && sd < days::D1995_01_01 && disc >= 5 && disc <= 7 && q < 2400) {
			val<int64_t> p = price[i];
			revenue = revenue + p * disc;
		}
	}
	return revenue;
}

// --- Q9: four probes (part filter, partsupp, supplier, orders) + grouped aggregation by (nation, year) ------------
// ctx: orderkey, partkey, suppkey, quantity, extendedprice, discount, pGreen, psKeys, psCost, psMask, sNation,
//      oKeys, oYear, oMask, agg (int64[25 * 7])
inline val<int64_t> sf1Q9(val<void**> ctx, val<int64_t> n) {
	auto orderKey = column<int64_t>(ctx, 0);
	auto partKey = column<int32_t>(ctx, 1);
	auto suppKey = column<int32_t>(ctx, 2);
	auto quantity = column<int64_t>(ctx, 3);
	auto price = column<int64_t>(ctx, 4);
	auto discount = column<int64_t>(ctx, 5);
	auto green = column<int8_t>(ctx, 6);
	auto psKeys = column<int64_t>(ctx, 7);
	auto psCost = column<int64_t>(ctx, 8);
	val<uint64_t> psMask = static_cast<val<uint64_t>>(val<int64_t>(*column<int64_t>(ctx, 9)));
	auto nation = column<int8_t>(ctx, 10);
	auto oKeys = column<int64_t>(ctx, 11);
	auto oYear = column<int64_t>(ctx, 12);
	val<uint64_t> oMask = static_cast<val<uint64_t>>(val<int64_t>(*column<int64_t>(ctx, 13)));
	auto agg = column<int64_t>(ctx, 14);
	for (val<int64_t> g = 0; g < 175; g = g + 1) {
		agg[g] = (int64_t) 0;
	}
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> pk = widen(val<int32_t>(partKey[i]));
		val<int8_t> isGreen = green[pk];
		if (isGreen != (int8_t) 0) {
			val<int64_t> sk = widen(val<int32_t>(suppKey[i]));
			val<int64_t> ps = probe(psKeys, psMask, pk * 16384 + sk);
			val<int64_t> o = probe(oKeys, oMask, orderKey[i]);
			if (ps >= 0 && o >= 0) {
				val<int64_t> p = price[i];
				val<int64_t> disc = discount[i];
				val<int64_t> cost = psCost[ps];
				val<int64_t> q = quantity[i];
				val<int64_t> amount = p * (100 - disc) - cost * q;
				val<int64_t> g = widen(val<int8_t>(nation[sk])) * 7 + val<int64_t>(oYear[o]);
				agg[g] = val<int64_t>(agg[g]) + amount;
			}
		}
	}
	val<int64_t> checksum = 0;
	for (val<int64_t> g = 0; g < 175; g = g + 1) {
		val<int64_t> v = agg[g];
		checksum = checksum * 31 + v;
	}
	return checksum;
}

// --- Q12: filter + probe orders for the priority + 2 x 2 counts --------------------------------------------------
// ctx: shipmode, shipdate, commitdate, receiptdate, orderkey, oKeys, oPriority, oMask
inline val<int64_t> sf1Q12(val<void**> ctx, val<int64_t> n) {
	auto shipMode = column<int8_t>(ctx, 0);
	auto shipDate = column<int32_t>(ctx, 1);
	auto commitDate = column<int32_t>(ctx, 2);
	auto receiptDate = column<int32_t>(ctx, 3);
	auto orderKey = column<int64_t>(ctx, 4);
	auto oKeys = column<int64_t>(ctx, 5);
	auto oPriority = column<int64_t>(ctx, 6);
	val<uint64_t> oMask = static_cast<val<uint64_t>>(val<int64_t>(*column<int64_t>(ctx, 7)));
	val<int64_t> mailHigh = 0, mailLow = 0, shipHigh = 0, shipLow = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int8_t> mode = shipMode[i];
		val<int32_t> rd = receiptDate[i];
		val<int32_t> cd = commitDate[i];
		val<int32_t> sd = shipDate[i];
		if ((mode == (int8_t) 2 || mode == (int8_t) 3) && cd < rd && sd < cd && rd >= days::D1994_01_01 &&
		    rd < days::D1995_01_01) {
			val<int64_t> slot = probe(oKeys, oMask, orderKey[i]);
			if (slot >= 0) {
				val<int64_t> priority = oPriority[slot];
				val<bool> high = priority <= 1;
				if (mode == (int8_t) 2) {
					if (high) {
						mailHigh = mailHigh + 1;
					} else {
						mailLow = mailLow + 1;
					}
				} else {
					if (high) {
						shipHigh = shipHigh + 1;
					} else {
						shipLow = shipLow + 1;
					}
				}
			}
		}
	}
	return ((mailHigh * 1000003 + mailLow) * 1000003 + shipHigh) * 1000003 + shipLow;
}

// --- Q14: filter on a month + dense probe of part for the promo flag ---------------------------------------------
// ctx: shipdate, partkey, extendedprice, discount, pPromo
inline val<int64_t> sf1Q14(val<void**> ctx, val<int64_t> n) {
	auto shipDate = column<int32_t>(ctx, 0);
	auto partKey = column<int32_t>(ctx, 1);
	auto price = column<int64_t>(ctx, 2);
	auto discount = column<int64_t>(ctx, 3);
	auto promo = column<int8_t>(ctx, 4);
	val<int64_t> promoRevenue = 0;
	val<int64_t> totalRevenue = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> sd = shipDate[i];
		if (sd >= days::D1995_09_01 && sd < days::D1995_10_01) {
			val<int64_t> p = price[i];
			val<int64_t> disc = discount[i];
			val<int64_t> revenue = p * (100 - disc);
			totalRevenue = totalRevenue + revenue;
			val<int8_t> isPromo = promo[widen(val<int32_t>(partKey[i]))];
			if (isPromo != (int8_t) 0) {
				promoRevenue = promoRevenue + revenue;
			}
		}
	}
	return promoRevenue * 1000003 + totalRevenue;
}

// --- Q18: hash aggregation sum(quantity) by orderkey (1.5 M groups) + the HAVING filter --------------------------
// ctx: orderkey, quantity, aggKeys, aggSums (both int64[mask + 1]), mask
inline val<int64_t> sf1Q18(val<void**> ctx, val<int64_t> n) {
	auto orderKey = column<int64_t>(ctx, 0);
	auto quantity = column<int64_t>(ctx, 1);
	auto keys = column<int64_t>(ctx, 2);
	auto sums = column<int64_t>(ctx, 3);
	val<int64_t> maskValue = *column<int64_t>(ctx, 4);
	val<uint64_t> mask = static_cast<val<uint64_t>>(maskValue);
	for (val<int64_t> s = 0; s <= maskValue; s = s + 1) {
		keys[s] = (int64_t) 0;
	}
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> key = orderKey[i];
		val<uint64_t> slot =
		    ((static_cast<val<uint64_t>>(key) * (uint64_t) 0x9e3779b97f4a7c15ULL) >> (uint64_t) 40) & mask;
		val<int64_t> candidate = keys[slot];
		while (candidate != 0 && candidate != key) {
			slot = (slot + (uint64_t) 1) & mask;
			candidate = keys[slot];
		}
		val<int64_t> q = quantity[i];
		if (candidate == 0) {
			keys[slot] = key;
			sums[slot] = q;
		} else {
			sums[slot] = val<int64_t>(sums[slot]) + q;
		}
	}
	val<int64_t> count = 0;
	val<int64_t> keySum = 0;
	for (val<int64_t> s = 0; s <= maskValue; s = s + 1) {
		val<int64_t> key = keys[s];
		if (key != 0) {
			val<int64_t> sum = sums[s];
			if (sum > 30000) {
				count = count + 1;
				keySum = keySum + key;
			}
		}
	}
	return count * 1000000007 + keySum;
}

// --- Q19: filter + dense probe of part + a disjunction of three conjunctions -------------------------------------
// ctx: shipinstruct, shipmode, partkey, quantity, extendedprice, discount, pBrand, pContainer, pSize
inline val<int64_t> sf1Q19(val<void**> ctx, val<int64_t> n) {
	auto shipInstruct = column<int8_t>(ctx, 0);
	auto shipMode = column<int8_t>(ctx, 1);
	auto partKey = column<int32_t>(ctx, 2);
	auto quantity = column<int64_t>(ctx, 3);
	auto price = column<int64_t>(ctx, 4);
	auto discount = column<int64_t>(ctx, 5);
	auto brand = column<int8_t>(ctx, 6);
	auto container = column<int8_t>(ctx, 7);
	auto size = column<int8_t>(ctx, 8);
	val<int64_t> revenue = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int8_t> instruct = shipInstruct[i];
		val<int8_t> mode = shipMode[i];
		if (instruct == (int8_t) 0 && (mode == (int8_t) 0 || mode == (int8_t) 1)) {
			val<int64_t> pk = widen(val<int32_t>(partKey[i]));
			val<int8_t> b = brand[pk];
			val<int8_t> c = container[pk];
			val<int8_t> s = size[pk];
			val<int64_t> q = quantity[i];
			val<bool> match1 =
			    b == (int8_t) 1 && c <= (int8_t) 3 && q >= 100 && q <= 1100 && s >= (int8_t) 1 && s <= (int8_t) 5;
			val<bool> match2 = b == (int8_t) 7 && c >= (int8_t) 4 && c <= (int8_t) 7 && q >= 1000 && q <= 2000 &&
			                   s >= (int8_t) 1 && s <= (int8_t) 10;
			val<bool> match3 = b == (int8_t) 13 && c >= (int8_t) 8 && c <= (int8_t) 11 && q >= 2000 && q <= 3000 &&
			                   s >= (int8_t) 1 && s <= (int8_t) 15;
			if (match1 || match2 || match3) {
				val<int64_t> p = price[i];
				val<int64_t> disc = discount[i];
				revenue = revenue + p * (100 - disc);
			}
		}
	}
	return revenue;
}

} // namespace nautilus::engine::benchmark::tpch
