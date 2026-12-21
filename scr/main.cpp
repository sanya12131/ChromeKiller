#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

// Оригинальные адреса ChromeKiller (отключение env-отражений)
static constexpr address_t addresses[] = {
	// Main vehicles
	0x00733275,
	0x00733FB6,
	// Trains
	0x00733365,
	0x00734276,
	// Boats
	0x0073357E,
	0x007344D1,
	// Big vehicles
	0x00733453,
	0x007343A6
};

static constexpr std::uint8_t patch_code = 0xEB;
static constexpr std::uint8_t orig_code  = 0x7A;

// D3D9SetRenderMaterialProperties (0x005DA790):
// Зануляем аргумент specularLighting ([esp+0x10]), чтобы блики отключались на любом качестве эффектов
static constexpr address_t spec_func_addr = 0x005DA790;
static std::uint8_t orig_spec_prolog[13]{};

static constexpr std::uint8_t patch_spec_prolog[] = {
	0xC7, 0x44, 0x24, 0x10, 0x00, 0x00, 0x00, 0x00, // mov dword ptr [esp+0x10], 0.0f
	0xE9, 0x00, 0x00, 0x00, 0x00                    // jmp back (заполняется динамически)
};

// Трамплин для выполнения затёртых инструкций пролога 0x005DA790
alignas( 16 ) static std::uint8_t spec_trampoline[32]{};

struct loader {
	loader() {
		// 1. Оригинальный ChromeKiller
		for ( auto address : addresses ) {
			write( address, patch_code );
		}

		// 2. Отключение бликов (specular) на любом уровне Visual FX Quality
		install_specular_patch();
	}

	~loader() {
		for ( auto address : addresses ) {
			write( address, orig_code );
		}
		write_bytes( spec_func_addr, orig_spec_prolog, sizeof( orig_spec_prolog ) );
	}

	static void install_specular_patch() {
		// В прологе 0x005DA790 первые 13 байт — целые инструкции:
		// 53                push ebx
		// 55                push ebp
		// 8B 6C 24 0C       mov ebp, [esp+0x0C]
		// 56                push esi
		// 8B 74 24 18       mov esi, [esp+0x18]
		// 57                push edi
		// 85 ED             test ebp, ebp
		constexpr std::size_t hook_size = 13;

		read_bytes( spec_func_addr, orig_spec_prolog, hook_size );

		// Собираем трамплин: обнуляем [esp+0x10], выполняем оригинальные 13 байт и прыгаем на 0x005DA790 + 13
		std::uint8_t tramp[32]{};
		std::size_t offset = 0;

		// mov dword ptr [esp+0x10], 0
		const std::uint8_t zero_spec[] = { 0xC7, 0x44, 0x24, 0x10, 0x00, 0x00, 0x00, 0x00 };
		std::memcpy( tramp + offset, zero_spec, sizeof( zero_spec ) );
		offset += sizeof( zero_spec );

		// Оригинальные 13 байт (в них нет относительных переходов)
		std::memcpy( tramp + offset, orig_spec_prolog, hook_size );
		offset += hook_size;

		// jmp 0x005DA790 + hook_size
		tramp[offset] = 0xE9;
		std::uintptr_t return_addr = spec_func_addr.value + hook_size;
		std::uintptr_t tramp_jmp_src = reinterpret_cast<std::uintptr_t>( spec_trampoline ) + offset + 5;
		std::int32_t rel_return = static_cast<std::int32_t>( return_addr - tramp_jmp_src );
		std::memcpy( tramp + offset + 1, &rel_return, sizeof( rel_return ) );

		write_bytes( reinterpret_cast<std::uintptr_t>( spec_trampoline ), tramp, sizeof( tramp ) );

		// Ставим jmp на трамплин в начало 0x005DA790 + NOP-ы
		std::uint8_t hook_bytes[hook_size]{};
		std::memset( hook_bytes, 0x90, hook_size );
		hook_bytes[0] = 0xE9;
		std::int32_t rel_to_tramp = static_cast<std::int32_t>(
			reinterpret_cast<std::uintptr_t>( spec_trampoline ) - ( spec_func_addr.value + 5 )
		);
		std::memcpy( hook_bytes + 1, &rel_to_tramp, sizeof( rel_to_tramp ) );

		write_bytes( spec_func_addr, hook_bytes, hook_size );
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
