#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

// Оригинальный ChromeKiller (отключение env-отражений на дистанции)
static constexpr address_t env_addresses[] = {
	0x00733275, 0x00733FB6, // Main vehicles
	0x00733365, 0x00734276, // Trains
	0x0073357E, 0x007344D1, // Boats
	0x00733453, 0x007343A6  // Big vehicles
};

static constexpr std::uint8_t env_patch_code = 0xEB;
static constexpr std::uint8_t env_orig_code  = 0x7A;

// CCustomCarEnvMapPipeline::GetFxSpecTexture (0x005D8BD0)
// Принудительно возвращаем nullptr (xor eax, eax; ret), чтобы блик vehiclespecdot64
// отключался на абсолютно всех авто (стандартных, кастомных, деталях) при любом качестве эффектов
static constexpr address_t get_spec_tex_addr = 0x005D8BD0;
static constexpr std::uint8_t spec_patch[] = {
	0x31, 0xC0, // xor eax, eax
	0xC3        // ret
};
static std::uint8_t spec_orig[sizeof( spec_patch )]{};

// Дополнительно обнуляем глобальный указатель на текстуру vehiclespecdot64 в памяти (0x00C02D74),
// если она уже была загружена из vehicle.txd до инициализации плагина
static constexpr address_t global_spec_tex_ptr = 0x00C02D74;

struct loader {
	loader() {
		// 1. Оригинальный ChromeKiller
		for ( auto address : env_addresses ) {
			write( address, patch_code_env() );
		}

		// 2. Отключение GetFxSpecTexture (возвращает nullptr для любого материала)
		read_bytes( get_spec_tex_addr, spec_orig, sizeof( spec_orig ) );
		write_bytes( get_spec_tex_addr, spec_patch, sizeof( spec_patch ) );

		// 3. Обнуление уже загруженного указателя на vehiclespecdot64 (если плагин подгружен с задержкой)
		if ( *static_cast<std::uintptr_t *>( global_spec_tex_ptr ) != 0 ) {
			write<std::uintptr_t>( global_spec_tex_ptr, 0 );
		}
	}

	~loader() {
		for ( auto address : env_addresses ) {
			write( address, env_orig_code );
		}
		write_bytes( get_spec_tex_addr, spec_orig, sizeof( spec_orig ) );
	}

	static constexpr std::uint8_t patch_code_env() { return env_patch_code; }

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
