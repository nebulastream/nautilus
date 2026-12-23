#include "nautilus/RuntimeBindingInfo.hpp"
#include <stdexcept>
#include <utility>

namespace nautilus {

namespace {

void appendField(std::string& schema, const std::string& field) {
	schema += std::to_string(field.size()) + ":" + field;
}

} // namespace

std::string runtime_binding::symbolName(std::string_view identity) {
	std::string symbol = "__nautilus_binding_";
	constexpr char digits[] = "0123456789abcdef";
	for (const unsigned char character : identity) {
		symbol.push_back(digits[character >> 4U]);
		symbol.push_back(digits[character & 15U]);
	}
	return symbol;
}

std::shared_ptr<const runtime_binding::Entry> RuntimeBindings::add(std::string identity, std::string type, size_t size,
                                                                   size_t align, void* address) {
	if (identity.empty() || address == nullptr) {
		throw std::invalid_argument("Runtime binding requires a nonempty identity and nonnull address");
	}
	if (entries_.contains(identity)) {
		throw std::invalid_argument("Duplicate runtime binding identity: " + identity);
	}
	auto symbol = runtime_binding::symbolName(identity);
	auto entry = std::make_shared<const runtime_binding::Entry>(
	    runtime_binding::Entry {std::move(identity), std::move(type), std::move(symbol), address, size, align});
	entries_.emplace(entry->identity, entry);
	return entry;
}

void RuntimeBindings::bindBytes(std::string identity, void* address, size_t size, size_t align) {
	auto type = "bytes(" + std::to_string(size) + "," + std::to_string(align) + ")";
	add(std::move(identity), std::move(type), size, align, address);
}

std::string RuntimeBindings::schema() const {
	std::string schema = "nautilus.runtime-bindings:";
	appendField(schema, std::to_string(entries_.size()));
	for (const auto& [identity, entry] : entries_) {
		appendField(schema, identity);
		appendField(schema, entry->type);
		appendField(schema, entry->symbol);
	}
	return schema;
}

std::vector<runtime_binding::SchemaEntry> RuntimeBindings::schemaEntries() const {
	std::vector<runtime_binding::SchemaEntry> result;
	result.reserve(entries_.size());
	for (const auto& [identity, entry] : entries_) {
		result.push_back({identity, entry->type, entry->symbol});
	}
	return result;
}

} // namespace nautilus
