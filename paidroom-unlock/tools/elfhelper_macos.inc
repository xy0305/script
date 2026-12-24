// Replacement for the DART_TARGET_OS_MACOS branch of blutter's ElfHelper::MapLibAppSo().
// Self-contained Mach-O 64 parsing (no dart::mach_o types), works with Dart 3.6 headers.
// Injected by tools/patch_blutter.py between "#if defined(DART_TARGET_OS_MACOS)" and "#else".
#if defined(DART_TARGET_OS_MACOS)
	// --- self-contained Mach-O 64 parsing ---
	uint8_t* base = (uint8_t*)lib;
	{
		uint32_t magic0 = *reinterpret_cast<const uint32_t*>(base);
		if (magic0 == 0xcafebabeu || magic0 == 0xbebafecau) {
			uint32_t nfat = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + 4));
			uint64_t slice_offset = 0;
			bool found = false;
			for (uint32_t i = 0; i < nfat; i++) {
				const uint8_t* a = base + 8 + i * 20;
				uint32_t cputype = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(a));
				uint32_t off = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(a + 8));
				if (cputype == 0x0100000cu) { // CPU_TYPE_ARM64
					slice_offset = off;
					found = true;
					break;
				}
			}
			if (!found)
				throw std::invalid_argument("Mach-O: No arm64 slice found in FAT binary");
			base += slice_offset;
		}
	}

	struct MH64 { uint32_t magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved; };
	struct LC { uint32_t cmd, cmdsize; };
	struct Seg64 { uint32_t cmd, cmdsize; char segname[16]; uint64_t vmaddr, vmsize, fileoff, filesize; uint32_t maxprot, initprot, nsects, flags; };
	struct SymTabCmd { uint32_t cmd, cmdsize, symoff, nsyms, stroff, strsize; };
	struct DySymTabCmd { uint32_t cmd, cmdsize, ilocalsym, nlocalsym, iextdefsym, nextdefsym, iundefsym, nundefsym,
		tocoff, ntoc, modtaboff, nmodtab, extrefsymoff, nextrefsyms, indirectsymoff, nindirectsyms, extreloff, nextrel, locreloff, nlocrel; };
	struct NList64 { uint32_t n_strx; uint8_t n_type, n_sect; uint16_t n_desc; uint64_t n_value; };

	const MH64* mh = (const MH64*)base;
	if (mh->magic != 0xfeedfacfu)
		throw std::invalid_argument("Mach-O: only little-endian 64-bit Mach-O is supported");

	struct SegRange { uint64_t vmaddr, vmsize, fileoff; };
	std::vector<SegRange> segs;
	const SymTabCmd* symtab = nullptr;
	const DySymTabCmd* dysymtab = nullptr;
	const uint8_t* cmd = base + 32;
	for (uint32_t i = 0; i < mh->ncmds; i++) {
		const LC* lc = (const LC*)cmd;
		if (lc->cmd == 0x19u) {
			const Seg64* sg = (const Seg64*)cmd;
			segs.push_back(SegRange{ sg->vmaddr, sg->vmsize, sg->fileoff });
		} else if (lc->cmd == 0x2u) {
			symtab = (const SymTabCmd*)cmd;
		} else if (lc->cmd == 0xbu) {
			dysymtab = (const DySymTabCmd*)cmd;
		}
		cmd += lc->cmdsize;
	}
	if (symtab == nullptr)
		throw std::invalid_argument("Mach-O: Could not locate symbol table.");
	if (dysymtab == nullptr)
		throw std::invalid_argument("Mach-O: Could not locate dynamic symbol table.");

	auto vmaddrToFileOffset = [&](uint64_t vmaddr) -> uint64_t {
		for (auto& s : segs) {
			if (vmaddr >= s.vmaddr && vmaddr < s.vmaddr + s.vmsize)
				return s.fileoff + (vmaddr - s.vmaddr);
		}
		throw std::invalid_argument("Mach-O: symbol vmaddr not within any segment");
	};

	const char* strtab = (const char*)(base + symtab->stroff);
	const NList64* nl = (const NList64*)(base + symtab->symoff);
	// iOS App.framework 的 symtab 很小（通常 5 条）；遍历全部符号，比只扫 extdef 更稳。
	const uint8_t* vm_snapshot_data = nullptr;
	const uint8_t* vm_snapshot_instructions = nullptr;
	const uint8_t* isolate_snapshot_data = nullptr;
	const uint8_t* isolate_snapshot_instructions = nullptr;

	for (uint32_t i = 0; i < symtab->nsyms; i++) {
		if (nl[i].n_strx == 0)
			continue;
		const char* name = strtab + nl[i].n_strx;
		const uint8_t** output = nullptr;
		if (strcmp(name, kVmSnapshotDataAsmSymbol) == 0) output = &vm_snapshot_data;
		else if (strcmp(name, kVmSnapshotInstructionsAsmSymbol) == 0) output = &vm_snapshot_instructions;
		else if (strcmp(name, kIsolateSnapshotDataAsmSymbol) == 0) output = &isolate_snapshot_data;
		else if (strcmp(name, kIsolateSnapshotInstructionsAsmSymbol) == 0) output = &isolate_snapshot_instructions;
		if (output != nullptr)
			*output = base + vmaddrToFileOffset(nl[i].n_value);
	}

	if (vm_snapshot_data == nullptr)
		throw std::invalid_argument("Mach-O: Cannot find Dart VM Snapshot Data");
	if (vm_snapshot_instructions == nullptr)
		throw std::invalid_argument("Mach-O: Cannot find Dart VM Snapshot Instructions");
	if (isolate_snapshot_data == nullptr)
		throw std::invalid_argument("Mach-O: Cannot find Dart Isolate Snapshot Data");
	if (isolate_snapshot_instructions == nullptr)
		throw std::invalid_argument("Mach-O: Cannot find Dart Isolate Snapshot Instructions");

	return LibAppInfo{
		base,
		vm_snapshot_data,
		vm_snapshot_instructions,
		isolate_snapshot_data,
		isolate_snapshot_instructions,
	};
