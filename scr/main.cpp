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

// Адреса RenderWare и GTA SA v1.0 US
static constexpr address_t addr_RwTexDictFindNamedTexture = 0x007F39F0;
static constexpr address_t addr_ms_pVehicleTxd            = 0x00B4E688; // RwTexDictionary**
static constexpr address_t addr_gpWhiteTexture            = 0x00B4E3EC; // RwTexture** (vehicleenvmap128)
static constexpr address_t addr_CTimer_Update             = 0x00561B10; // Вызывается каждый кадр

using RwTexDictionaryFindNamedTexture_t = void *( __cdecl * )( void *dict, const char *name );

static HANDLE g_worker_thread = nullptr;
static volatile bool g_running = true;

static void zero_texture_raster( void *tex ) {
	if ( !tex ) return;
	// В RwTexture по смещению 0x00 находится указатель RwRaster* raster.
	// Зануляем его: текстура остаётся в словаре (нет крашей при выгрузке), но рендер её игнорирует.
	auto *raster_ptr = reinterpret_cast<std::uintptr_t *>( tex );
	if ( *raster_ptr != 0 ) {
		*raster_ptr = 0;
	}
}

static void purge_vehicle_textures() {
	// 1. Зануляем глобальную vehicleenvmap128, если загружена
	void *white_tex = *static_cast<void **>( addr_gpWhiteTexture );
	if ( white_tex ) {
		zero_texture_raster( white_tex );
	}

	// 2. Ищем в vehicle.txd все три текстуры и зануляем их raster
	void *veh_txd = *static_cast<void **>( addr_ms_pVehicleTxd );
	if ( veh_txd ) {
		auto find_tex = reinterpret_cast<RwTexDictionaryFindNamedTexture_t>( static_cast<void *>( addr_RwTexDictFindNamedTexture ) );
		const char *names[] = { "vehicleenvmap128", "xvehicleenv128", "vehiclespecdot64" };

		for ( const char *name : names ) {
			if ( void *tex = find_tex( veh_txd, name ) ) {
				zero_texture_raster( tex );
			}
		}
	}
}

static DWORD WINAPI watcher_thread( LPVOID ) {
	// Ждём, пока игра загрузит vehicle.txd (ASI грузится раньше инициализации моделей)
	while ( g_running ) {
		purge_vehicle_textures();
		Sleep( 500 );
	}
	return 0;
}

struct loader {
	loader() {
		for ( auto address : env_addresses ) {
			write( address, patch_code );
		}
		g_running = true;
		g_worker_thread = CreateThread( nullptr, 0, watcher_thread, nullptr, 0, nullptr );
	}

	~loader() {
		g_running = false;
		if ( g_worker_thread ) {
			WaitForSingleObject( g_worker_thread, 1000 );
			CloseHandle( g_worker_thread );
		}
		for ( auto address : env_addresses ) {
			write( address, orig_code );
		}
	}

	template<typename T> static void write( address_t address, T value ) {
		auto orig_vp = set_protect( address, sizeof( T ), PAGE_EXECUTE_READWRITE );
		*static_cast<T *>( address ) = value;
		set_protect( address, sizeof( T ), orig_vp );
	}

	static DWORD set_protect( address_t address, DWORD size, DWORD new_protect ) {
		DWORD oldVP;
		VirtualProtect( address, size, new_protect, &oldVP );
		return oldVP;
	}
} loader;
