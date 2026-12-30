#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

struct patch_entry_t {
	address_t address;
	std::uint8_t orig_byte;
	std::uint8_t patch_byte;
};

// 1. Отключение второго прохода хрома (vehicleenv)
static constexpr patch_entry_t chrome_patches[] = {
	// Main vehicles
	{ 0x00733275, 0x7A, 0xEB },
	{ 0x00733FB6, 0x7A, 0xEB },
	// Trains
	{ 0x00733365, 0x7A, 0xEB },
	{ 0x00734276, 0x7A, 0xEB },
	// Boats
	{ 0x0073357E, 0x7A, 0xEB },
	{ 0x007344D1, 0x7A, 0xEB },
	// Big vehicles
	{ 0x00733453, 0x7A, 0xEB },
	{ 0x007343A6, 0x7A, 0xEB }
};

// 2. Отключение солнечного блика (vehiclespecdot64) на High / Very High
// Переводим условные переходы проверки FxQuality (>= FXQUALITY_HIGH) в безусловный пропуск
static constexpr patch_entry_t spec_patches[] = {
	{ 0x005D9A8F, 0x7C, 0xEB }, // CVehicleModelInfo::SetEditableMaterials (jl -> jmp)
	{ 0x005D9ABE, 0x7C, 0xEB }  // CVehicleModelInfo::SetEditableMaterials (jl -> jmp)
};

namespace mem {
	inline DWORD set_protect( address_t address, SIZE_T size, DWORD new_protect ) {
		DWORD old_vp = 0;
		VirtualProtect( address, size, new_protect, &old_vp );
		return old_vp;
	}

	inline void write_byte( address_t address, std::uint8_t value ) {
		auto old_vp = set_protect( address, 1, PAGE_EXECUTE_READWRITE );
		*static_cast<std::uint8_t *>( address ) = value;
		set_protect( address, 1, old_vp );
	}

	// Безопасная запись: патчит только если в памяти лежит ожидаемый байт
	inline void apply_safe( const patch_entry_t &entry ) {
		std::uint8_t current = *static_cast<std::uint8_t *>( entry.address );
		if ( current == entry.orig_byte ) {
			write_byte( entry.address, entry.patch_byte );
		}
	}

	inline void restore_safe( const patch_entry_t &entry ) {
		std::uint8_t current = *static_cast<std::uint8_t *>( entry.address );
		if ( current == entry.patch_byte ) {
			write_byte( entry.address, entry.orig_byte );
		}
	}
}

// Хук на CGame::Process (0x0053E981 -> вызов 0x0053BEE0), чтобы удержать патчи поверх других ASI
static constexpr std::uintptr_t hook_call_addr = 0x0053E981;
static std::uint8_t orig_call_bytes[5] = { 0 };
static bool hook_installed = false;

using game_process_fn = void( __cdecl * )();
static game_process_fn orig_game_process = nullptr;

void __cdecl hk_game_process() {
	// Принудительно удерживаем отключение спекуляра даже на High / Very High
	// На Low/Medium игра сама пропускает этот блок, на High/Very High — сработает наш JMP
	for ( const auto &p : chrome_patches ) {
		if ( *static_cast<std::uint8_t *>( p.address ) != p.patch_byte ) {
			mem::write_byte( p.address, p.patch_byte );
		}
	}

	for ( const auto &p : spec_patches ) {
		if ( *static_cast<std::uint8_t *>( p.address ) != p.patch_byte ) {
			mem::write_byte( p.address, p.patch_byte );
		}
	}

	if ( orig_game_process ) {
		orig_game_process();
	}
}

void install_hook() {
	auto *ptr = static_cast<std::uint8_t *>( address_t( hook_call_addr ) );
	if ( ptr[0] != 0xE8 ) return; // Проверка, что это инструкция CALL rel32

	std::memcpy( orig_call_bytes, ptr, 5 );

	std::int32_t rel_offset = *reinterpret_cast<std::int32_t *>( ptr + 1 );
	orig_game_process = reinterpret_cast<game_process_fn>( hook_call_addr + 5 + rel_offset );

	auto old_vp = mem::set_protect( hook_call_addr, 5, PAGE_EXECUTE_READWRITE );
	std::int32_t new_rel = reinterpret_cast<std::uintptr_t>( &hk_game_process ) - ( hook_call_addr + 5 );
	ptr[0] = 0xE8;
	*reinterpret_cast<std::int32_t *>( ptr + 1 ) = new_rel;
	mem::set_protect( hook_call_addr, 5, old_vp );

	hook_installed = true;
}

void remove_hook() {
	if ( !hook_installed ) return;
	auto *ptr = static_cast<std::uint8_t *>( address_t( hook_call_addr ) );
	auto old_vp = mem::set_protect( hook_call_addr, 5, PAGE_EXECUTE_READWRITE );
	std::memcpy( ptr, orig_call_bytes, 5 );
	mem::set_protect( hook_call_addr, 5, old_vp );
	hook_installed = false;
}

struct loader {
	loader() {
		for ( const auto &p : chrome_patches ) mem::apply_safe( p );
		for ( const auto &p : spec_patches ) mem::apply_safe( p );
		install_hook();
	}

	~loader() {
		remove_hook();
		for ( const auto &p : spec_patches ) mem::restore_safe( p );
		for ( const auto &p : chrome_patches ) mem::restore_safe( p );
	}
} g_loader;
