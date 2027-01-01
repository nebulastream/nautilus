#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: callees and calls.

namespace nautilus::tracing::nirtrace {

// ---- callees -------------------------------------------------------------------------------------------------------

uint32_t NirTracer::pointerEntry(nir::PointerKind kind, const void* address, uint8_t provenance) {
	auto& session = *session_;
	auto& module = scope_->trace.module();
	if (session.namer != nullptr || session.buildId) {
		// The entry is named here, as it is created, so that its mode and provenance are final before the eligibility
		// scan and every cache key (07 §3): the namer first, then the ELF build id and offset, else mode 0.
		auto it = session.namedAddresses.find(address);
		if (it == session.namedAddresses.end()) {
			TracingSession::NamedAddress named;
			std::optional<std::string> name;
			if (session.namer != nullptr && *session.namer) {
				name = (*session.namer)(address);
			}
			if (name && !name->empty()) {
				named.mode = static_cast<uint8_t>(nir::PointerMode::PortableByName);
				named.nameId = module.internName(*name);
			} else if (const auto location = session.buildId ? process::locateInElf(address) : std::nullopt) {
				named.mode = static_cast<uint8_t>(nir::PointerMode::PortableBuildId);
				named.nameId = module.internName(location->buildId);
				named.address = location->offset;
			}
			it = session.namedAddresses.emplace(address, named).first;
		}
		if (it->second.mode != 0) {
			// a portable traced address is `Literal`; the other kinds carry no provenance (13 §4.7)
			const uint8_t portableProvenance = static_cast<uint8_t>(nir::Provenance::Literal);
			return module.internPointer(nir::PointerRecord {static_cast<uint8_t>(kind), it->second.mode,
			                                                portableProvenance, 0, it->second.nameId,
			                                                it->second.address, 0});
		}
	}
	session.processLocal = true;
	return module.internPointer(
	    nir::PointerRecord {static_cast<uint8_t>(kind), 0, provenance, 0, 0, reinterpret_cast<uintptr_t>(address), 0});
}

uint32_t NirTracer::pointerEntry(nir::PointerKind kind, std::string_view name) {
	auto& module = scope_->trace.module();
	return module.internPointer(
	    nir::PointerRecord {static_cast<uint8_t>(kind), static_cast<uint8_t>(nir::PointerMode::PortableByName),
	                        static_cast<uint8_t>(nir::Provenance::Literal), 0, module.internName(name), 0, 0});
}

uint32_t NirTracer::signatureOf(Type result, const std::vector<TypedValueRef>& arguments) {
	std::vector<nir::TypeWord> params;
	params.reserve(arguments.size());
	for (const auto& a : arguments) {
		params.push_back(typeWord(a.type));
	}
	return scope_->trace.module().internSignature(typeWord(result), params);
}

uint32_t NirTracer::externalCallee(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                   FunctionAttributes fnAttrs) {
	TracingSession::CalleeCacheEntry* entry = nullptr;
	// four bits per argument type (a core Type has fewer than sixteen values; a call that passes a value of an
	// extension type is not cached)
	uint64_t types = 0;
	uint8_t typeBits = 0;
	if (arguments.size() <= TracingSession::CALLEE_CACHE_MAX_ARGUMENTS) {
		for (const auto& a : arguments) {
			types = (types << 4) | static_cast<uint64_t>(a.type);
			typeBits |= static_cast<uint8_t>(a.type);
		}
	}
	if (arguments.size() <= TracingSession::CALLEE_CACHE_MAX_ARGUMENTS && typeBits < 16) {
		const auto attrs = attrBits(fnAttrs);
		const uint64_t h = (reinterpret_cast<uintptr_t>(fptn) * 0x9E3779B97F4A7C15ull) ^
		                   (types * 0xC2B2AE3D27D4EB4Full) ^ (static_cast<uint64_t>(attrs) << 7) ^
		                   static_cast<uint64_t>(resultType);
		auto& cache = session_->calleeCache;
		if (cache == nullptr) {
			cache = std::make_unique<std::array<TracingSession::CalleeCacheEntry, TracingSession::CALLEE_CACHE_SIZE>>();
		}
		entry = &(*cache)[(h >> 24) % TracingSession::CALLEE_CACHE_SIZE];
		if (entry->callee != nir::NONE && entry->target == fptn && entry->argumentTypes == types &&
		    entry->attrs == attrs && entry->resultType == static_cast<uint8_t>(resultType) &&
		    entry->argumentCount == arguments.size()) {
			return entry->callee;
		}
		entry->target = fptn;
		entry->argumentTypes = types;
		entry->attrs = attrs;
		entry->resultType = static_cast<uint8_t>(resultType);
		entry->argumentCount = static_cast<uint8_t>(arguments.size());
		entry->callee = nir::NONE;
	}
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.signature = signatureOf(resultType, arguments);
	record.attrs = attrBits(fnAttrs);
	record.target = pointerEntry(nir::PointerKind::Callee, fptn, 0);
	const auto callee = scope_->trace.module().internCallee(record);
	if (entry != nullptr) {
		entry->callee = callee;
	}
	return callee;
}

uint32_t NirTracer::importedCallee(std::string_view moduleName, std::string_view functionName, Type resultType,
                                   const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	auto& module = scope_->trace.module();
	auto& index = session_->importIndex;
	const auto moduleId = module.internName(moduleName);
	const auto functionId = module.internName(functionName);
	const auto signature = signatureOf(resultType, arguments);
	const auto attrs = attrBits(fnAttrs);
	// an import is one (module, function): the function of a module that is imported twice states one signature and
	// one set of assumptions, or the module would not link against one export
	const auto key = (static_cast<uint64_t>(moduleId) << 32) | functionId;
	auto it = index.find(key);
	if (it == index.end()) {
		it = index.emplace(key, module.addImport(nir::ImportRecord {moduleId, functionId, signature, attrs})).first;
	} else if (module.imports[it->second].signature != signature || module.imports[it->second].attrs != attrs) {
		throw RuntimeException(fmt::format("NIR trace: '{}'.'{}' is imported twice with a different signature or "
		                                   "different assumed attributes",
		                                   moduleName, functionName));
	}
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::Imported);
	record.target = it->second;
	record.signature = signature;
	record.attrs = attrs;
	return module.internCallee(record);
}

uint32_t NirTracer::internalCallee(uint32_t functionIndex) {
	auto& session = *session_;
	if (session.functionStates[functionIndex].callee == nir::NONE) {
		// the signature and the attributes are those of the function, which is only known when it is traced: they are
		// written in when the session ends (TracingSession::finish)
		nir::CalleeRecord record {};
		record.kind = static_cast<uint8_t>(nir::CalleeKind::Internal);
		record.target = functionIndex;
		session.module.callees.push_back(record);
		session.functionStates[functionIndex].callee = static_cast<uint32_t>(session.module.callees.size() - 1);
	}
	return session.functionStates[functionIndex].callee;
}

uint32_t NirTracer::cleanupList() {
	auto& module = scope_->trace.module();
	if (activeDestructors_.empty()) {
		// nearly every call: nothing to destroy, and no list to put together on the heap
		constexpr uint32_t none[] = {0};
		return module.addExtra(none);
	}
	std::vector<uint32_t> list;
	list.reserve(1 + 2 * activeDestructors_.size());
	list.push_back(static_cast<uint32_t>(activeDestructors_.size()));
	// destruction order (13 §3.4): the reverse of the order the objects were registered in
	for (auto it = activeDestructors_.rbegin(); it != activeDestructors_.rend(); ++it) {
		const auto& d = *it;
		list.push_back(destructorCallee(d.ptr));
		list.push_back(d.address.ref);
	}
	return module.addExtra(list);
}

namespace {

/// Whether both are the same expression of the code. Its strings are the same objects then.
bool isSamePlace(const SourceLocation& a, const SourceLocation& b) {
	return a.line == b.line && a.column == b.column && a.file == b.file && a.function == b.function;
}

/// What `checkOperands` compares of the function that is called: its name and where it is made. Not its address or its
/// index: one that is a local variable is somewhere else on the stack when `checkPaths` runs the code again.
uint64_t identityOf(const NautilusFunctionDefinition& definition) {
	const auto& place = definition.location();
	return hashOf(definition.name()) ^ (static_cast<uint64_t>(place.line) << 32 | place.column) ^
	       reinterpret_cast<uintptr_t>(place.function);
}

} // namespace

uint32_t NirTracer::nautilusFunctionIndex(const NautilusFunctionDefinition* definition,
                                          const std::function<void()>& fwrapper, FunctionAttributes fnAttrs,
                                          bool takesAddress) {
	auto& session = *session_;
	uint32_t index;
	auto& atAddress = session.registeredFunctions[definition];
	const auto known = std::find_if(atAddress.begin(), atAddress.end(), [&](const auto& registered) {
		return registered.captures == definition->captures() && registered.name == definition->name() &&
		       isSamePlace(registered.location, definition->location());
	});
	if (known != atAddress.end()) {
		index = known->index;
	} else {
		// registered for tracing on first sight, by its name (two functions of one name get distinct ones)
		std::string name = definition->name();
		if (session.usedFunctionNames.contains(name)) {
			const std::string base = name;
			uint32_t suffix = 1;
			do {
				++suffix;
				name = base + "_" + std::to_string(suffix);
			} while (session.usedFunctionNames.contains(name));
			log::warn("Two distinct NautilusFunctions are named '{}'; tracing the second as '{}'. Give them distinct "
			          "names to keep generated code readable.",
			          base, name);
		}
		session.usedFunctionNames.insert(name);
		index = session.indexOf(name);
		atAddress.push_back({definition->name(), definition->location(), definition->captures(), index});
		session.functionsToTrace.push_back(
		    compiler::CompilableFunction(name, fwrapper, definition->attributes(), definition, definition->location()));
	}
	// what every call of the function states is what the function may be assumed to guarantee; taking the address
	// makes no promise
	session.noteCallAttributes(index, takesAddress ? 0u : attrBits(fnAttrs));
	return index;
}

// ---- calls ---------------------------------------------------------------------------------------------------------

__attribute__((always_inline)) inline uint32_t NirTracer::callList(const std::vector<TypedValueRef>& arguments,
                                                                   const CallUnwinding& unwinding,
                                                                   std::optional<uint32_t> attributes) {
	// a call with few arguments needs no heap
	uint32_t inlineWords[24];
	std::vector<uint32_t> heapWords;
	uint32_t* words = inlineWords;
	if (arguments.size() + 4 > std::size(inlineWords)) {
		heapWords.resize(arguments.size() + 4);
		words = heapWords.data();
	}
	size_t used = 0;
	words[used++] = static_cast<uint32_t>(arguments.size());
	for (const auto& a : arguments) {
		words[used++] = a.ref;
	}
	words[used++] = unwinding.mayThrow ? cleanupList() : nir::NO_UNWIND;
	uint32_t thunk = nir::NONE;
	if (unwinding.mayThrow && unwinding.isNative) {
		if (unwinding.captureThunk == nullptr) {
			throw RuntimeException("NIR trace: a native call that may throw has no capture thunk");
		}
		thunk = pointerEntry(nir::PointerKind::CaptureThunk, unwinding.captureThunk, 0);
	}
	words[used++] = thunk;
	if (attributes) {
		words[used++] = *attributes;
	}
	return scope_->trace.module().addExtra(std::span<const uint32_t>(words, used));
}

TypedValueRef& NirTracer::recordCall(uint32_t first, const Snapshot& tag, uint32_t callee, Type resultType,
                                     const std::vector<TypedValueRef>& arguments, const CallUnwinding& unwinding) {
	const auto id = emit(NOp::Call, typeInfo(resultType).id, 0, callee, 0, callList(arguments, unwinding));
	return finish(first, tag, id, resultType);
}

inline TypedValueRef& NirTracer::traceNativeCall(void* fptn, Type resultType,
                                                 const std::vector<TypedValueRef>& arguments,
                                                 FunctionAttributes fnAttrs, const CallUnwinding& unwinding) {
	return traceOperation([&] { return operandsOf(arguments, fptn); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = scope_->trace.nextId();
		                      const auto callee = externalCallee(fptn, resultType, arguments, fnAttrs);
		                      return recordCall(first, tag, callee, resultType, arguments, unwinding);
	                      });
}

TypedValueRef& NirTracer::traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                    FunctionAttributes fnAttrs) {
	return traceNativeCall(fptn, resultType, arguments, fnAttrs, {});
}

TypedValueRef& NirTracer::traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                         const std::vector<TypedValueRef>& arguments,
                                                         FunctionAttributes fnAttrs, void* captureFunc) {
	return traceNativeCall(fptn, resultType, arguments, fnAttrs, {!fnAttrs.noUnwind, true, captureFunc});
}

inline TypedValueRef& NirTracer::traceNativePointerCall(const TypedValueRef& fnPtrRef, Type resultType,
                                                        const std::vector<TypedValueRef>& arguments,
                                                        FunctionAttributes fnAttrs, const CallUnwinding& unwinding) {
	return traceOperation([&] { return operandsOf(arguments, nullptr, fnPtrRef.ref); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = scope_->trace.nextId();
		                      const auto signature = signatureOf(resultType, arguments);
		                      const auto id = emit(NOp::CallIndirect, typeInfo(resultType).id, 0, fnPtrRef.ref,
		                                           signature, callList(arguments, unwinding, attrBits(fnAttrs)));
		                      return finish(first, tag, id, resultType);
	                      });
}

TypedValueRef& NirTracer::traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
                                            void*) {
	return traceNativePointerCall(fnPtrRef, resultType, arguments, fnAttrs, {});
}

TypedValueRef& NirTracer::traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs, void* captureFunc) {
	return traceNativePointerCall(fnPtrRef, resultType, arguments, fnAttrs, {!fnAttrs.noUnwind, true, captureFunc});
}

TypedValueRef& NirTracer::traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	return traceOperation(
	    [&] { return mixOperand(mixOperand(operandsOf(arguments), hashOf(moduleName)), hashOf(functionName)); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    const auto first = scope_->trace.nextId();
		    const auto callee = importedCallee(moduleName, functionName, resultType, arguments, fnAttrs);
		    // no capture thunk: the engine bridges exceptions between Nautilus frames itself (13 §5.7)
		    return recordCall(first, tag, callee, resultType, arguments, {.mayThrow = !fnAttrs.noUnwind});
	    });
}

inline TypedValueRef& NirTracer::traceInternalCall(const NautilusFunctionDefinition* definition,
                                                   const std::function<void()>& fwrapper, Type resultType,
                                                   const std::vector<TypedValueRef>& arguments,
                                                   FunctionAttributes fnAttrs, bool mayThrow) {
	return traceOperation([&] { return mixOperand(operandsOf(arguments), identityOf(*definition)); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
		                      const auto first = scope_->trace.nextId();
		                      return recordCall(first, tag, internalCallee(function), resultType, arguments,
		                                        {.mayThrow = mayThrow});
	                      });
}

TypedValueRef& NirTracer::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                            const std::function<void()>& fwrapper, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	return traceInternalCall(definition, fwrapper, resultType, arguments, fnAttrs, false);
}

TypedValueRef& NirTracer::traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
                                                                 const std::function<void()>& fwrapper, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs) {
	return traceInternalCall(definition, fwrapper, resultType, arguments, fnAttrs, !fnAttrs.noUnwind);
}

TypedValueRef& NirTracer::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                   const std::function<void()>& fwrapper) {
	return traceOperation([&] { return mixOperand(static_cast<uint32_t>(NOp::FuncAddr), identityOf(*definition)); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto function = nautilusFunctionIndex(definition, fwrapper, {}, true);
		                      const auto first = scope_->trace.nextId();
		                      const auto id = emit(NOp::FuncAddr, TypeId::Ptr, 0, internalCallee(function));
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

} // namespace nautilus::tracing::nirtrace
