#include "camera_geometry.h"
#include "photo_ui_input.h"
#include <windows.h>
#include <Xinput.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace {

using Byte = std::byte;
using photo_mode::Basis;
using photo_mode::CameraInput;
using photo_mode::FreeCamera;
using photo_mode::PackedPosition;
using photo_mode::Vector;
using UpdateCamera = void (*)(Byte*);
using ReadAxis = float (*)(int, std::uint32_t);
using ReadButton = bool (*)(int, std::uint32_t);
using DisableControl = void (*)(int, std::uint32_t, bool);
using LockInput = void (*)(Byte*);
using SdlGamepadButton = bool (*)(void*, int);
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t supported_timestamp = 0x6AF783D4;
constexpr std::uint32_t supported_image_size = 0x0B06D000;
constexpr wchar_t supported_image[] = L"larp-image-b99f876b74d4a77f.dll";
constexpr std::size_t director_pointer_rva = 0x098C14C8;
constexpr std::size_t director_vtable_rva = 0x063D97E0;
constexpr std::size_t camera_vtable_rva = 0x063D96D0;
constexpr std::size_t camera_update_rva = 0x03222D50;
constexpr std::size_t camera_update_slot = 32;
constexpr std::size_t read_axis_rva = 0x00A33560;
constexpr std::size_t read_button_rva = 0x00B1AFB0;
constexpr std::size_t disable_control_rva = 0x04BED290;
constexpr std::size_t input_lock_rva = 0x0AAD44E0;
constexpr std::size_t lock_input_rva = 0x00004B40;
constexpr std::size_t unlock_input_rva = 0x04D9DAB0;

constexpr std::size_t director_camera = 0x2D0;
constexpr std::size_t director_photo_speed = 0x3AC;
constexpr std::size_t director_move_lock = 0x430;
constexpr std::size_t director_flags = 0x434;
constexpr std::size_t director_camera_flags = 0x435;
constexpr std::size_t director_restore_flags = 0x436;
constexpr std::size_t camera_lens = 0x50;
constexpr std::size_t camera_fov = 0x70;
constexpr std::size_t camera_flags = 0xC4;
constexpr std::size_t camera_right = 0x20;
constexpr std::size_t camera_forward = 0x30;
constexpr std::size_t camera_up = 0x40;

constexpr std::uint32_t move_left_right = 0x4D8FB4C1;
constexpr std::uint32_t move_up_down = 0xFDA83190;
constexpr std::uint32_t look_left_right = 0xA987235F;
constexpr std::uint32_t look_up_down = 0xD2047988;
constexpr std::uint32_t left_trigger = 0x26E9DC00;
constexpr std::uint32_t right_trigger = 0x8CC9CD42;
constexpr std::uint32_t dpad_up = 0x911CB09E;
constexpr std::uint32_t dpad_down = 0x4403F97F;
constexpr std::uint32_t dpad_left = 0xAD7FCC5B;
constexpr std::uint32_t dpad_right = 0x65F9EC5B;
constexpr std::uint32_t hide_ui_button = 0xD596CFB0;
constexpr std::uint32_t reset_camera_button = 0xA8F6DE66;

HMODULE module_handle;
Byte* image;
UpdateCamera native_update;
SRWLOCK position_lock = SRWLOCK_INIT;
Byte* tracked_camera;
std::optional<FreeCamera> free_camera;
Clock::time_point previous_frame;
photo_mode::PhotoUiInput photo_ui_input;
std::atomic<SdlGamepadButton> original_sdl_button;
std::atomic<ULONGLONG> suppress_dpad_until;
std::atomic<ULONGLONG> sdl_buttons_sampled_at;
std::atomic<WORD> sdl_buttons;
std::atomic<void*> sdl_camera_pad;

void log(const char* message) {
    wchar_t path[1024];
    const DWORD length = GetModuleFileNameW(module_handle, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path)) return;
    wchar_t* filename = std::wcsrchr(path, L'\\');
    if (!filename) return;
    constexpr wchar_t log_name[] = L"PhotoModeFreeLook.log";
    ++filename;
    if (static_cast<std::size_t>(path + std::size(path) - filename) < std::size(log_name)) return;
    std::memcpy(filename, log_name, sizeof(log_name));
    const HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written;
    WriteFile(file, message, static_cast<DWORD>(std::strlen(message)), &written, nullptr);
    WriteFile(file, "\r\n", 2, &written, nullptr);
    CloseHandle(file);
}

template <class T>
T field(const Byte* object, std::size_t offset) {
    T result;
    std::memcpy(&result, object + offset, sizeof(result));
    return result;
}

Vector vector(const Byte* object, std::size_t offset) {
    struct FloatVector { float x, y, z; };
    const auto value = field<FloatVector>(object, offset);
    return {value.x, value.y, value.z};
}

void write_vector(Byte* object, std::size_t offset, Vector vector) {
    const float values[]{static_cast<float>(vector.x), static_cast<float>(vector.y), static_cast<float>(vector.z)};
    std::memcpy(object + offset, values, sizeof(values));
}

float axis(std::uint32_t control) {
    const auto read = reinterpret_cast<ReadAxis>(image + read_axis_rva);
    const float value = read(2, control);
    return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
}

bool held(std::uint32_t control) {
    return reinterpret_cast<ReadButton>(image + read_button_rva)(2, control) || axis(control) > 0.5f;
}

bool sdl_camera_button(void* pad, int button) {
    constexpr int north = 3;
    constexpr int up = 11;
    constexpr int right = 14;
    const bool down = original_sdl_button.load()(pad, button);
    const bool dpad = button >= up && button <= right;
    if (button != north && !dpad) return down;

    if (down && button == north) sdl_camera_pad.store(pad);
    const void* active_pad = sdl_camera_pad.load();
    if (!active_pad || pad == active_pad) {
        const auto mask = static_cast<WORD>(dpad ? XINPUT_GAMEPAD_DPAD_UP << (button - up) : XINPUT_GAMEPAD_Y);
        if (down) sdl_buttons.fetch_or(mask);
        else sdl_buttons.fetch_and(static_cast<WORD>(~mask));
        sdl_buttons_sampled_at.store(GetTickCount64());
    }
    return down && (!dpad || GetTickCount64() >= suppress_dpad_until.load());
}

bool install_sdl_dpad_filter() {
    const auto module = GetModuleHandleW(L"SDL3.dll");
    if (!module) return false;
    const auto* entry = reinterpret_cast<const Byte*>(GetProcAddress(module, "SDL_GetGamepadButton"));
    if (!entry) return false;
    constexpr unsigned char thunk[]{0x48, 0xff, 0x25};
    if (std::memcmp(entry, thunk, sizeof(thunk)) != 0) return false;
    const auto displacement = field<std::int32_t>(entry, sizeof(thunk));
    auto* slot = reinterpret_cast<void* volatile*>(reinterpret_cast<std::uintptr_t>(entry)
        + sizeof(thunk) + sizeof(displacement) + displacement);
    MEMORY_BASIC_INFORMATION memory{};
    if (reinterpret_cast<std::uintptr_t>(slot) % alignof(void*) != 0
        || !VirtualQuery(const_cast<void**>(slot), &memory, sizeof(memory))
        || memory.AllocationBase != module || memory.State != MEM_COMMIT) return false;

    void* target = *slot;
    if (!VirtualQuery(target, &memory, sizeof(memory)) || memory.AllocationBase != module
        || !(memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
        return false;
    }

    DWORD old_protection;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), PAGE_READWRITE, &old_protection)) return false;
    original_sdl_button.store(reinterpret_cast<SdlGamepadButton>(target));
    const bool installed = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(&sdl_camera_button), target) == target;
    DWORD unused;
    VirtualProtect(const_cast<void**>(slot), sizeof(*slot), old_protection, &unused);
    return installed;
}

std::optional<WORD> xbox_buttons() {
    static DWORD slot = XUSER_MAX_COUNT;
    static Clock::time_point retry_after;
    XINPUT_STATE state{};
    if (slot == XUSER_MAX_COUNT || XInputGetState(slot, &state) != ERROR_SUCCESS) {
        slot = XUSER_MAX_COUNT;
        const auto now = Clock::now();
        if (now < retry_after) return std::nullopt;
        retry_after = now + std::chrono::seconds(1);
        for (DWORD candidate = 0; candidate < XUSER_MAX_COUNT; ++candidate) {
            if (XInputGetState(candidate, &state) != ERROR_SUCCESS) continue;
            slot = candidate;
            break;
        }
        if (slot == XUSER_MAX_COUNT) return std::nullopt;
    }
    return state.Gamepad.wButtons;
}

struct FrameInput {
    CameraInput controls;
    bool reset;
};

FrameInput read_input(bool movement_locked) {
    static const bool sdl_filter_installed = [] {
        const bool installed = install_sdl_dpad_filter();
        log(installed ? "Photo Studio D-pad filter installed" : "Photo Studio is using the native D-pad filter");
        return installed;
    }();
    const auto now = GetTickCount64();
    auto controller_buttons = xbox_buttons();
    if (!controller_buttons && now - sdl_buttons_sampled_at.load() < 150) controller_buttons = sdl_buttons.load();
    const WORD physical_buttons = controller_buttons.value_or(0);
    auto* lock = image + input_lock_rva;
    reinterpret_cast<LockInput>(image + lock_input_rva)(lock);
    const bool hide_down = controller_buttons ? (physical_buttons & XINPUT_GAMEPAD_Y) != 0 : held(hide_ui_button);
    const bool capture_dpad = photo_ui_input.capture_dpad(hide_down, movement_locked);
    // Expire the filter if Photo Studio's camera is destroyed without another update.
    suppress_dpad_until.store(capture_dpad ? now + 150 : 0);
    FrameInput result{};
    if (!movement_locked) {
        result.reset = held(reset_camera_button);
        Vector& movement = result.controls.movement;
        movement.x = photo_mode::axis_response(axis(move_left_right), 0.12);
        movement.y = -photo_mode::axis_response(axis(move_up_down), 0.12);
        movement.z = photo_mode::axis_response(axis(right_trigger) - axis(left_trigger), 0.04);
        result.controls.yaw = photo_mode::axis_response(axis(look_left_right), 0.12);
        result.controls.pitch = -photo_mode::axis_response(axis(look_up_down), 0.12);
        if (capture_dpad) {
            result.controls.zoom = static_cast<int>(held(dpad_up)) - static_cast<int>(held(dpad_down));
            result.controls.roll = static_cast<int>(held(dpad_left)) - static_cast<int>(held(dpad_right));
            if (!sdl_filter_installed) {
                const auto disable = reinterpret_cast<DisableControl>(image + disable_control_rva);
                for (const auto control : {dpad_up, dpad_down, dpad_left, dpad_right}) disable(2, control, true);
            }
        }
    }
    reinterpret_cast<LockInput>(image + unlock_input_rva)(lock);
    // The menu's actions are disabled while the interface is hidden. Use the
    // physical D-pad for the camera so it remains usable during that time.
    if (capture_dpad) {
        if (physical_buttons & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) {
            result.controls.zoom = static_cast<int>((physical_buttons & XINPUT_GAMEPAD_DPAD_UP) != 0)
                - static_cast<int>((physical_buttons & XINPUT_GAMEPAD_DPAD_DOWN) != 0);
        }
        if (physical_buttons & (XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)) {
            result.controls.roll = static_cast<int>((physical_buttons & XINPUT_GAMEPAD_DPAD_LEFT) != 0)
                - static_cast<int>((physical_buttons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0);
        }
    }
    return result;
}

void update_photo_camera(Byte* camera) {
    auto* director = field<Byte*>(image, director_pointer_rva);
    const bool belongs_to_photo_mode = director
        && field<const Byte*>(director, 0) == image + director_vtable_rva
        && field<Byte*>(director, director_camera) == camera
        && (field<std::uint8_t>(director, director_flags) & 2)
        && (field<std::uint8_t>(director, director_camera_flags) & 4);
    const bool reset = belongs_to_photo_mode
        && ((field<std::uint8_t>(director, director_restore_flags) & 8)
            || (field<std::uint8_t>(camera, camera_flags) & 8));

    native_update(camera);

    AcquireSRWLockExclusive(&position_lock);
    if (!belongs_to_photo_mode || tracked_camera != camera) {
        free_camera.reset();
        suppress_dpad_until.store(0);
        photo_ui_input = {};
        tracked_camera = belongs_to_photo_mode ? camera : nullptr;
    }
    if (belongs_to_photo_mode) {
        const auto now = Clock::now();
        const bool locked = field<std::uint32_t>(director, director_move_lock) != 0;
        const auto input = read_input(locked);
        const Basis native_basis{vector(camera, camera_right), vector(camera, camera_forward), vector(camera, camera_up)};
        if (reset || input.reset) {
            free_camera.reset();
        } else if (!free_camera && native_basis.is_rotation()) {
            const auto lens = field<PackedPosition>(camera, camera_lens).world();
            if (PackedPosition::pack(lens)) free_camera.emplace(lens, native_basis);
        }
        if (free_camera) {
            if (native_basis.is_rotation()) {
                const double elapsed = std::chrono::duration<double>(now - previous_frame).count();
                const double dt = previous_frame == Clock::time_point{} ? 0.0 : elapsed;
                const float speed = field<float>(director, director_photo_speed);
                const Basis basis = free_camera->advance(native_basis, input.controls, dt,
                    std::isfinite(speed) && speed >= 0.0f && speed <= 1.0f ? speed : 1.0f);
                write_vector(camera, camera_right, basis.right);
                write_vector(camera, camera_forward, basis.forward);
                write_vector(camera, camera_up, basis.up);
            }
            const auto lens = PackedPosition::pack(free_camera->position());
            if (lens) std::memcpy(camera + camera_lens, &*lens, sizeof(*lens));
            const float fov = free_camera->fov(field<float>(camera, camera_fov));
            std::memcpy(camera + camera_fov, &fov, sizeof(fov));
        }
        previous_frame = now;
    } else {
        previous_frame = {};
    }
    ReleaseSRWLockExclusive(&position_lock);
}

void install() {
    const auto dos = field<IMAGE_DOS_HEADER>(image, 0);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)) || dos.e_lfanew > 4096) {
        log("Invalid game image header");
        return;
    }
    const auto pe = field<IMAGE_NT_HEADERS64>(image, dos.e_lfanew);
    constexpr unsigned char signature[]{0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57};
    constexpr unsigned char axis_signature[]{0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x89, 0xD6};
    if (pe.Signature != IMAGE_NT_SIGNATURE || pe.FileHeader.TimeDateStamp != supported_timestamp
        || pe.OptionalHeader.SizeOfImage != supported_image_size
        || std::memcmp(image + camera_update_rva, signature, sizeof(signature)) != 0
        || std::memcmp(image + read_axis_rva, axis_signature, sizeof(axis_signature)) != 0) {
        log("Camera code did not match the supported build");
        return;
    }

    auto** slot = reinterpret_cast<void**>(image + camera_vtable_rva) + camera_update_slot;
    const auto stock_address = image + camera_update_rva;
    if (*slot != stock_address) {
        log("The camera slot is already in use");
        return;
    }

    // Retain this module until the game exits so a camera update can never
    // call an unloaded DLL.
    DWORD old_protection;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protection)) {
        log("Could not access the camera slot");
        return;
    }
    HMODULE pinned;
    const bool can_install = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
        | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&module_handle), &pinned) != FALSE;
    native_update = reinterpret_cast<UpdateCamera>(stock_address);
    void* previous = can_install ? InterlockedCompareExchangePointer(slot,
        reinterpret_cast<void*>(&update_photo_camera), stock_address) : nullptr;
    DWORD unused;
    VirtualProtect(slot, sizeof(*slot), old_protection, &unused);
    log(previous == stock_address ? "Native camera hook installed" : "Native camera hook was not installed");
}

DWORD WINAPI initialize(LPVOID) {
    for (unsigned attempt = 0; attempt < 1200; ++attempt) {
        const auto game = GetModuleHandleW(supported_image);
        if (game) {
            image = reinterpret_cast<Byte*>(game);
            install();
            return 0;
        }
        Sleep(100);
    }
    log("The supported Series X game image did not load");
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        module_handle = module;
        // The loader maps mods before the title. The worker waits outside
        // DllMain for the game image and leaves the loading thread available.
        const HANDLE worker = CreateThread(nullptr, 0, initialize, nullptr, 0, nullptr);
        if (worker) CloseHandle(worker);
    }
    return TRUE;
}
