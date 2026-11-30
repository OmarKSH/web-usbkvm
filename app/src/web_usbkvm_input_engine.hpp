#pragma once
#include "usbkvm_device.hpp"
#include "usbkvm_mcu.hpp"
#include <cstdint>
#include <mutex>
#include <set>
#include <string>

namespace usbkvm {

	class KvmInputEngine {
	public:
		explicit KvmInputEngine(UsbKvmDevice *dev = nullptr);

		// Attach or switch the active USBKVM device at runtime (nullptr disconnects)
		void set_device(UsbKvmDevice *dev);
		bool has_device() const;
		void release_device_state();

		void set_key_code(const std::string &code, bool pressed);
		void clear_keys();

		// Reuses main_window.cpp's button bitmask, normalized x/y (0.0..1.0), and scroll delta (-1/0/+1)
		void set_mouse_button(int button_num, bool pressed);
		void set_mouse_pos(double norm_x, double norm_y);
		void move_mouse_rel(double dx, double dy);
		void send_scroll(int scroll_delta);

		// Reuses type_window.cpp's s_scancodes ASCII table and press+release report sequence
		void type_ascii_text(const std::string &text, int delay_ms = 25);

		void release_all();

	private:
		using Mod = UsbKvmMcu::KeyboardReport::Modifier;
		using Btn = UsbKvmMcu::MouseReport::Button;

		void reset_state_locked();
		void send_keyboard_locked();
		void send_mouse_locked(int8_t vscroll);

		UsbKvmDevice *m_dev = nullptr;
		mutable std::mutex m_mtx;

		Mod m_mod = Mod::NONE;
		std::set<uint8_t> m_keys_pressed;

		std::set<int> m_buttons_pressed;
		double m_cursor_x = 0.0;
		double m_cursor_y = 0.0;
	};

} // namespace usbkvm
