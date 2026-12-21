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

// 2. Патч в CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x005D9900):
// Ветка проверки качества эффектов для рендера спекулярного блика (0x005D9B56: 7C -> EB)
// Отключает как vehiclespecdot64, так и D3D-блик на отдельных деталях кузова на любом FX Quality
static constexpr address_t spec_branch_addr = 0x005D9B56;
static std::uint8_t orig_spec_branch = 0;

// 3. Адреса для мгновенного обнуления raster у vehicleenvmap128, xvehicleenv128 и vehiclespecdot64
static constexpr address_t addr_RwTexDictFindNamedTexture = 0x007F39F0;
static constexpr address_t addr_ms_pVehicleTxd            = 0x00B4E688;
static constexpr address_t addr_gpWhiteTexture            = 0x00B4E3EC;

using RwTexDictionaryFindNamedTexture_t = void *( __cdecl * )( void *dict, const char *name );

static HANDLE g_worker_thread = nullptr;
static volatile bool g_running = true;

static void zero_texture_raster( void *tex ) {
	if ( !tex ) return;
	auto *raster_ptr = reinterpret_cast<std::uintptr_t *>( tex );
	if ( *raster_ptr != 0 ) {
		*raster_ptr = 0;
	}
}

static bool purge_vehicle_textures() {
	void *white_tex = *static_cast<void **>( addr_gpWhiteTexture );
	if ( white_tex ) {
		zero_texture_raster( white_tex );
	}

	void *veh_txd = *static_cast<void **>( addr_ms_pVehicleTxd );
	if ( veh_txd ) {
		auto find_tex = reinterpret_cast<RwTexDictionaryFindNamedTexture_t>( static_cast<void *>( addr_RwTexDictFindNamedTexture ) );
		const char *names[] = { "vehicleenvmap128", "xvehicleenv128", "vehiclespecdot64" };

		for ( const char *name : names ) {
			if ( void *tex = find_tex( veh_txd, name ) ) {
				zero_texture_raster( tex );
			}
		}
		return true;
	}
	return false;
}

static DWORD WINAPI watcher_thread( LPVOID ) {
	// Опрашиваем каждые 10 мс до первой успешной очистки vehicle.txd, чтобы успеть до спавна первых авто
	while ( g_running ) {
		if ( purge_vehicle_textures() ) {
			Sleep( 500 ); // После первой очистки достаточно редкой проверки
		} else {
			Sleep( 10 );
		}
	}
	return 0;
}

struct loader {
	loader() {
		// 1. Оригинальный ChromeKiller
		for ( auto address : env_addresses ) {
			write( address, patch_code );
		}

		// 2. Отключение ветки рендера спекулярного блика (только если по адресу стоит условный переход 0x7C / 0x74 / 0x75 / 0x7E)
		orig_spec_branch = *static_cast<std::uint8_t *>( spec_branch_addr );
		if ( orig_spec_branch == 0x7C || orig_spec_branch == 0x74 || orig_spec_branch == 0x75 || orig_spec_branch == 0x7E ) {
			write( spec_branch_addr, patch_code );
		}

		// 3. Мгновенное обнуление raster у текстур в vehicle.txd (индивидуальные .txd машин не трогаем)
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
		if ( orig_spec_branch != 0 ) {
			write( spec_branch_addr, orig_spec_branch );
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
