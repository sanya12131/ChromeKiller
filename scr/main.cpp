#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

// 1. Оригинальный ChromeKiller (отключение прохода отражений в CVisibilityPlugins)
static constexpr address_t env_addresses[] = {
	0x00733275, 0x00733FB6, // Main vehicles
	0x00733365, 0x00734276, // Trains
	0x0073357E, 0x007344D1, // Boats
	0x00733453, 0x007343A6  // Big vehicles
};

static constexpr std::uint8_t patch_code = 0xEB;
static constexpr std::uint8_t orig_code  = 0x7A;

// 2. Прямые 5-байтовые вызовы RwTextureRead для vehicleenvmap128, xvehicleenv128 и vehiclespecdot64
// Заменяем call 0x007F3AC0 (E8 xx xx xx xx) на возврат nullptr (31 C0 90 90 90 -> xor eax, eax; nop; nop; nop)
static constexpr address_t tex_read_calls[] = {
	0x004C879B, // CVehicleModelInfo::LoadEnvironmentMaps -> "vehicleenvmap128"
	0x005DA59B, // CCustomCarEnvMapPipeline -> "xvehicleenv128" / env tex
	0x005DA5C3  // CCustomCarEnvMapPipeline -> "vehiclespecdot64"
};

static constexpr std::uint8_t null_tex_patch[5] = { 0x31, 0xC0, 0x90, 0x90, 0x90 }; // xor eax, eax; nop x3
static std::uint8_t orig_tex_calls[3][5]{};

// Адреса для очистки уже загруженного vehicle.txd (если плагин загружен с задержкой)
static constexpr address_t addr_RwTexDictFindNamedTexture = 0x007F39F0;
static constexpr address_t addr_RwTexDictRemoveTexture    = 0x007F39C0;
static constexpr address_t addr_ms_pVehicleTxd            = 0x00B4E688;
static constexpr address_t addr_gpWhiteTexture            = 0x00B4E3EC;

using RwTexDictionaryFindNamedTexture_t = void *( __cdecl * )( void *dict, const char *name );
using RwTexDictionaryRemoveTexture_t    = void *( __cdecl * )( void *texture );

struct loader {
	loader() {
		// Патч дистанции рендера отражений (оригинальный ChromeKiller)
		for ( auto address : env_addresses ) {
			write( address, patch_code );
		}

		// Отключаем чтение vehicleenvmap128, xvehicleenv128 и vehiclespecdot64 (безопасный 5-байтовый патч без трамплинов)
		for ( std::size_t i = 0; i < 3; ++i ) {
			read_bytes( tex_read_calls[i], orig_tex_calls[i], 5 );
			// Проверяем, что по адресу действительно стоит инструкция CALL (0xE8)
			if ( orig_tex_calls[i][0] == 0xE8 ) {
				write_bytes( tex_read_calls[i], null_tex_patch, 5 );
			}
		}

		// Зануляем уже загруженные текстуры в vehicle.txd, если игра уже инициализировала их
		purge_loaded_textures();
	}

	~loader() {
		for ( auto address : env_addresses ) {
			write( address, orig_code );
		}
		for ( std::size_t i = 0; i < 3; ++i ) {
			if ( orig_tex_calls[i][0] == 0xE8 ) {
				write_bytes( tex_read_calls[i], orig_tex_calls[i], 5 );
			}
		}
	}

	static void purge_loaded_textures() {
		if ( *static_cast<std::uintptr_t *>( addr_gpWhiteTexture ) != 0 ) {
			write<std::uintptr_t>( addr_gpWhiteTexture, 0 );
		}

		void *veh_txd = *static_cast<void **>( addr_ms_pVehicleTxd );
		if ( veh_txd ) {
			auto find_tex   = reinterpret_cast<RwTexDictionaryFindNamedTexture_t>( static_cast<void *>( addr_RwTexDictFindNamedTexture ) );
			auto remove_tex = reinterpret_cast<RwTexDictionaryRemoveTexture_t>( static_cast<void *>( addr_RwTexDictRemoveTexture ) );
			const char *names[] = { "vehicleenvmap128", "xvehicleenv128", "vehiclespecdot64" };

			for ( const char *tex_name : names ) {
				if ( void *tex = find_tex( veh_txd, tex_name ) ) {
					remove_tex( tex );
				}
			}
		}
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
