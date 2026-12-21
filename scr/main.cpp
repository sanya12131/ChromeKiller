#include <cstdint>
#include <cstring>
#include <windows.h>

struct address_t {
	std::uintptr_t value = 0;

	constexpr address_t( std::uintptr_t address ) : value( address ) {}

	template<typename T> operator T *() const { return reinterpret_cast<T *>( value ); }
};

// Оригинальные адреса ChromeKiller (отключение прохода отражений в CVisibilityPlugins)
static constexpr address_t env_addresses[] = {
	0x00733275, 0x00733FB6, // Main vehicles
	0x00733365, 0x00734276, // Trains
	0x0073357E, 0x007344D1, // Boats
	0x00733453, 0x007343A6  // Big vehicles
};

static constexpr std::uint8_t patch_code = 0xEB;
static constexpr std::uint8_t orig_code  = 0x7A;

// Адреса RenderWare и GTA SA v1.0 US
static constexpr address_t addr_RwTexDictFindNamedTexture = 0x007F39F0;
static constexpr address_t addr_RwTexDictRemoveTexture    = 0x007F39C0;
static constexpr address_t addr_RwTextureRead             = 0x007F3AC0;
static constexpr address_t addr_ms_pVehicleTxd            = 0x00B4E688; // RwTexDictionary*
static constexpr address_t addr_gpWhiteTexture            = 0x00B4E3EC; // RwTexture* (vehicleenvmap128)

using RwTexDictionaryFindNamedTexture_t = void *( __cdecl * )( void *dict, const char *name );
using RwTexDictionaryRemoveTexture_t    = void *( __cdecl * )( void *texture );
using RwTextureRead_t                   = void *( __cdecl * )( const char *name, const char *maskName );

static std::uint8_t orig_find_bytes[6]{};
static std::uint8_t orig_read_bytes[6]{};

alignas( 16 ) static std::uint8_t tramp_find[32]{};
alignas( 16 ) static std::uint8_t tramp_read[32]{};

static bool is_blocked_vehicle_texture( const char *name ) {
	if ( !name ) return false;
	return _stricmp( name, "vehicleenvmap128" ) == 0 ||
	       _stricmp( name, "xvehicleenv128" ) == 0 ||
	       _stricmp( name, "vehiclespecdot64" ) == 0;
}

static void *__cdecl Hooked_RwTexDictionaryFindNamedTexture( void *dict, const char *name ) {
	if ( is_blocked_vehicle_texture( name ) ) {
		return nullptr;
	}
	return reinterpret_cast<RwTexDictionaryFindNamedTexture_t>( static_cast<void *>( tramp_find ) )( dict, name );
}

static void *__cdecl Hooked_RwTextureRead( const char *name, const char *maskName ) {
	if ( is_blocked_vehicle_texture( name ) ) {
		return nullptr;
	}
	return reinterpret_cast<RwTextureRead_t>( static_cast<void *>( tramp_read ) )( name, maskName );
}

struct loader {
	loader() {
		// 1. Оригинальный патч ChromeKiller
		for ( auto address : env_addresses ) {
			write( address, patch_code );
		}

		// 2. Хук на поиск текстур в TXD-словарях (0x007F39F0)
		// Пролог 0x007F39F0 (6 байт):
		// 8B 44 24 04    mov eax, [esp+4]
		// 85 C0          test eax, eax
		install_trampoline_hook( addr_RwTexDictFindNamedTexture, &Hooked_RwTexDictionaryFindNamedTexture, tramp_find, orig_find_bytes, 6 );

		// 3. Хук на прямое чтение текстуры по имени (0x007F3AC0)
		// Пролог 0x007F3AC0 (6 байт):
		// 8B 44 24 04    mov eax, [esp+4]
		// 85 C0          test eax, eax
		install_trampoline_hook( addr_RwTextureRead, &Hooked_RwTextureRead, tramp_read, orig_read_bytes, 6 );

		// 4. Зануляем уже загруженные в память текстуры (если плагин инициализирован после загрузки vehicle.txd)
		purge_loaded_textures();
	}

	~loader() {
		for ( auto address : env_addresses ) {
			write( address, orig_code );
		}
		write_bytes( addr_RwTexDictFindNamedTexture, orig_find_bytes, sizeof( orig_find_bytes ) );
		write_bytes( addr_RwTextureRead, orig_read_bytes, sizeof( orig_read_bytes ) );
	}

	static void purge_loaded_textures() {
		// Зануляем глобальный указатель на vehicleenvmap128
		if ( *static_cast<std::uintptr_t *>( addr_gpWhiteTexture ) != 0 ) {
			write<std::uintptr_t>( addr_gpWhiteTexture, 0 );
		}

		// Если vehicle.txd уже загружен в память, убираем из него все 3 текстуры
		void *veh_txd = *static_cast<void **>( addr_ms_pVehicleTxd );
		if ( veh_txd ) {
			auto orig_find   = reinterpret_cast<RwTexDictionaryFindNamedTexture_t>( static_cast<void *>( tramp_find ) );
			auto remove_tex  = reinterpret_cast<RwTexDictionaryRemoveTexture_t>( static_cast<void *>( addr_RwTexDictRemoveTexture ) );
			const char *names[] = { "vehicleenvmap128", "xvehicleenv128", "vehiclespecdot64" };

			for ( const char *tex_name : names ) {
				if ( void *tex = orig_find( veh_txd, tex_name ) ) {
					remove_tex( tex );
				}
			}
		}
	}

	static void install_trampoline_hook( address_t target, void *detour, std::uint8_t *tramp, std::uint8_t *orig_backup, std::size_t len ) {
		read_bytes( target, orig_backup, len );

		std::memcpy( tramp, orig_backup, len );
		tramp[len] = 0xE9;
		std::int32_t rel_back = static_cast<std::int32_t>( ( target.value + len ) - ( reinterpret_cast<std::uintptr_t>( tramp ) + len + 5 ) );
		std::memcpy( tramp + len + 1, &rel_back, sizeof( rel_back ) );
		set_protect( reinterpret_cast<std::uintptr_t>( tramp ), 32, PAGE_EXECUTE_READWRITE );

		std::uint8_t jmp_patch[16]{};
		std::memset( jmp_patch, 0x90, len );
		jmp_patch[0] = 0xE9;
		std::int32_t rel_to_detour = static_cast<std::int32_t>( reinterpret_cast<std::uintptr_t>( detour ) - ( target.value + 5 ) );
		std::memcpy( jmp_patch + 1, &rel_to_detour, sizeof( rel_to_detour ) );

		write_bytes( target, jmp_patch, len );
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
