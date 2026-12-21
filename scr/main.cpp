#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

// Оригинальный ChromeKiller (отключение env1 на дистанции)
static constexpr address_t env_addresses[] = {
	0x00733275, 0x00733FB6, // Main vehicles
	0x00733365, 0x00734276, // Trains
	0x0073357E, 0x007344D1, // Boats
	0x00733453, 0x007343A6  // Big vehicles
};

static constexpr std::uint8_t patch_code = 0xEB;
static constexpr std::uint8_t orig_code  = 0x7A;

// Перехват вызова CustomPipeMaterialSetup (0x005DA560) в CCustomCarEnvMapPipeline::CustomPipeInstanceCB (0x005DA610)
// В оригинале по адресу 0x005DA63F стоит: call 0x005DA560 (E8 1C FF FF FF)
static constexpr address_t setup_call_addr = 0x005DA63F;
static std::uint8_t orig_call_bytes[5]{};

// Трамплин: вызывает оригинальный CustomPipeMaterialSetup, затем снимает бит 0x4 (vehiclespecdot64) с material + 0x10
alignas( 16 ) static std::uint8_t setup_trampoline[32]{};

struct loader {
	loader() {
		for ( auto address : env_addresses ) {
			write( address, patch_code );
		}
		install_spec_flag_patch();
	}

	~loader() {
		for ( auto address : env_addresses ) {
			write( address, orig_code );
		}
		write_bytes( setup_call_addr, orig_call_bytes, sizeof( orig_call_bytes ) );
	}

	static void install_spec_flag_patch() {
		read_bytes( setup_call_addr, orig_call_bytes, sizeof( orig_call_bytes ) );

		// Машинный код трамплина (cdecl: [esp+4] = RpMaterial*):
		// 8B 44 24 04          mov eax, [esp+4]
		// 50                   push eax
		// B8 60 A5 5D 00       mov eax, 0x005DA560
		// FF D0                call eax
		// 83 C4 04             add esp, 4
		// 8B 4C 24 04          mov ecx, [esp+4]
		// 83 61 10 FB          and dword ptr [ecx+0x10], ~0x4  (сбрасываем флаг vehiclespecdot64)
		// C3                   ret
		static constexpr std::uint8_t tramp_code[] = {
			0x8B, 0x44, 0x24, 0x04,
			0x50,
			0xB8, 0x60, 0xA5, 0x5D, 0x00,
			0xFF, 0xD0,
			0x83, 0xC4, 0x04,
			0x8B, 0x4C, 0x24, 0x04,
			0x83, 0x61, 0x10, 0xFB,
			0xC3
		};

		std::memcpy( setup_trampoline, tramp_code, sizeof( tramp_code ) );
		set_protect( reinterpret_cast<std::uintptr_t>( setup_trampoline ), sizeof( setup_trampoline ), PAGE_EXECUTE_READWRITE );

		std::uint8_t new_call[5]{};
		new_call[0] = 0xE8; // call rel32
		std::int32_t rel = static_cast<std::int32_t>(
			reinterpret_cast<std::uintptr_t>( setup_trampoline ) - ( setup_call_addr.value + 5 )
		);
		std::memcpy( new_call + 1, &rel, sizeof( rel ) );

		write_bytes( setup_call_addr, new_call, sizeof( new_call ) );
	}

	template<typename T> static void write( address_t address, T value ) {
		auto orig_vp = set_protect( address, sizeof( T ), PAGE_EXECUTE_READWRITE );
		*static_cast<T *>( address ) = value;
		set_protect( address, sizeof( T ), orig_vp );
	}

	static void write_bytes( address_t address, const void *data, std::size_t size ) {
		auto orig_vp = set_protect( address, static_cast<DWORD>( size ), PAGE_EXECUTE_READWRITE );
		std::memcpy( static_cast<void *>( address ), data, size );
		set_protect( address, static_cast<DWORD>( size ), orig_vp );
	}

	static void read_bytes( address_t address, void *out, std::size_t size ) {
		std::memcpy( out, static_cast<const void *>( address ), size );
	}

	static DWORD set_protect( address_t address, DWORD size, DWORD new_protect ) {
		DWORD oldVP;
		VirtualProtect( address, size, new_protect, &oldVP );
		return oldVP;
	}
} loader;
