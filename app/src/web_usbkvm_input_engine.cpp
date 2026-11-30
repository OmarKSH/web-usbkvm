#include "web_usbkvm_input_engine.hpp"
#include "mshal.hpp"
#include <chrono>
#include <iostream>
#include <thread>

namespace usbkvm {

	namespace {

		struct KeyItem {
			uint8_t scancode;
			UsbKvmMcu::KeyboardReport::Modifier mod;
		};

		// Same s_scancodes table from type_window.cpp
		static constexpr std::array<KeyItem, 128> s_scancodes = {{
			/* 0x00 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x01 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x02 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x03 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x04 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x05 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x06 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x07 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x08 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x09 '\t' */ KeyItem{0x2b, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0A '\n' */ KeyItem{0x28, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0B */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0C */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0D '\r' */ KeyItem{0x28, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0E */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x0F */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x10 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x11 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x12 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x13 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x14 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x15 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x16 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x17 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x18 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x19 */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1A */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1B */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1C */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1D */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1E */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x1F */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x20 ' ' */ KeyItem{0x2c, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x21 '!' */ KeyItem{0x1e, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x22 '"' */ KeyItem{0x34, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x23 '#' */ KeyItem{0x20, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x24 '$' */ KeyItem{0x21, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x25 '%' */ KeyItem{0x22, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x26 '&' */ KeyItem{0x24, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x27 '\'' */ KeyItem{0x34, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x28 '(' */ KeyItem{0x26, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x29 ')' */ KeyItem{0x27, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x2A '*' */ KeyItem{0x25, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x2B '+' */ KeyItem{0x2e, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x2C ',' */ KeyItem{0x36, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x2D '-' */ KeyItem{0x2d, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x2E '.' */ KeyItem{0x37, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x2F '/' */ KeyItem{0x38, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x30 '0' */ KeyItem{0x27, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x31 '1' */ KeyItem{0x1e, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x32 '2' */ KeyItem{0x1f, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x33 '3' */ KeyItem{0x20, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x34 '4' */ KeyItem{0x21, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x35 '5' */ KeyItem{0x22, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x36 '6' */ KeyItem{0x23, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x37 '7' */ KeyItem{0x24, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x38 '8' */ KeyItem{0x25, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x39 '9' */ KeyItem{0x26, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x3A ':' */ KeyItem{0x33, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x3B ';' */ KeyItem{0x33, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x3C '<' */ KeyItem{0x36, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x3D '=' */ KeyItem{0x2e, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x3E '>' */ KeyItem{0x37, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x3F '?' */ KeyItem{0x38, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x40 '@' */ KeyItem{0x1f, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x41 'A' */ KeyItem{0x04, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x42 'B' */ KeyItem{0x05, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x43 'C' */ KeyItem{0x06, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x44 'D' */ KeyItem{0x07, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x45 'E' */ KeyItem{0x08, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x46 'F' */ KeyItem{0x09, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x47 'G' */ KeyItem{0x0a, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x48 'H' */ KeyItem{0x0b, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x49 'I' */ KeyItem{0x0c, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4A 'J' */ KeyItem{0x0d, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4B 'K' */ KeyItem{0x0e, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4C 'L' */ KeyItem{0x0f, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4D 'M' */ KeyItem{0x10, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4E 'N' */ KeyItem{0x11, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x4F 'O' */ KeyItem{0x12, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x50 'P' */ KeyItem{0x13, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x51 'Q' */ KeyItem{0x14, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x52 'R' */ KeyItem{0x15, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x53 'S' */ KeyItem{0x16, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x54 'T' */ KeyItem{0x17, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x55 'U' */ KeyItem{0x18, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x56 'V' */ KeyItem{0x19, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x57 'W' */ KeyItem{0x1a, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x58 'X' */ KeyItem{0x1b, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x59 'Y' */ KeyItem{0x1c, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x5A 'Z' */ KeyItem{0x1d, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x5B '[' */ KeyItem{0x2f, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x5C '\\' */ KeyItem{0x32, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x5D ']' */ KeyItem{0x30, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x5E '^' */ KeyItem{0x23, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x5F '_' */ KeyItem{0x2d, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x60 '`' */ KeyItem{0x34, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x61 'a' */ KeyItem{0x04, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x62 'b' */ KeyItem{0x05, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x63 'c' */ KeyItem{0x06, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x64 'd' */ KeyItem{0x07, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x65 'e' */ KeyItem{0x08, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x66 'f' */ KeyItem{0x09, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x67 'g' */ KeyItem{0x0a, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x68 'h' */ KeyItem{0x0b, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x69 'i' */ KeyItem{0x0c, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6A 'j' */ KeyItem{0x0d, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6B 'k' */ KeyItem{0x0e, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6C 'l' */ KeyItem{0x0f, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6D 'm' */ KeyItem{0x10, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6E 'n' */ KeyItem{0x11, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x6F 'o' */ KeyItem{0x12, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x70 'p' */ KeyItem{0x13, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x71 'q' */ KeyItem{0x14, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x72 'r' */ KeyItem{0x15, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x73 's' */ KeyItem{0x16, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x74 't' */ KeyItem{0x17, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x75 'u' */ KeyItem{0x18, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x76 'v' */ KeyItem{0x19, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x77 'w' */ KeyItem{0x1a, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x78 'x' */ KeyItem{0x1b, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x79 'y' */ KeyItem{0x1c, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x7A 'z' */ KeyItem{0x1d, UsbKvmMcu::KeyboardReport::Modifier::NONE},
			/* 0x7B '{' */ KeyItem{0x2f, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x7C '|' */ KeyItem{0x32, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x7D '}' */ KeyItem{0x30, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x7E '~' */ KeyItem{0x35, UsbKvmMcu::KeyboardReport::Modifier::LEFTSHIFT},
			/* 0x7F */ KeyItem{0x00, UsbKvmMcu::KeyboardReport::Modifier::NONE},
		}};

		static const std::unordered_map<std::string, uint8_t> g_usb_usage_by_code = {
			{"KeyA", 0x04}, {"KeyB", 0x05}, {"KeyC", 0x06}, {"KeyD", 0x07}, {"KeyE", 0x08},
			{"KeyF", 0x09}, {"KeyG", 0x0A}, {"KeyH", 0x0B}, {"KeyI", 0x0C}, {"KeyJ", 0x0D},
			{"KeyK", 0x0E}, {"KeyL", 0x0F}, {"KeyM", 0x10}, {"KeyN", 0x11}, {"KeyO", 0x12},
			{"KeyP", 0x13}, {"KeyQ", 0x14}, {"KeyR", 0x15}, {"KeyS", 0x16}, {"KeyT", 0x17},
			{"KeyU", 0x18}, {"KeyV", 0x19}, {"KeyW", 0x1A}, {"KeyX", 0x1B}, {"KeyY", 0x1C},
			{"KeyZ", 0x1D},
			{"Digit1", 0x1E}, {"Digit2", 0x1F}, {"Digit3", 0x20}, {"Digit4", 0x21}, {"Digit5", 0x22},
			{"Digit6", 0x23}, {"Digit7", 0x24}, {"Digit8", 0x25}, {"Digit9", 0x26}, {"Digit0", 0x27},
			{"Enter", 0x28}, {"NumpadEnter", 0x58},
			{"Escape", 0x29}, {"Backspace", 0x2A}, {"Tab", 0x2B}, {"Space", 0x2C},
			{"Minus", 0x2D}, {"Equal", 0x2E}, {"BracketLeft", 0x2F}, {"BracketRight", 0x30},
			{"Backslash", 0x31}, {"IntlBackslash", 0x64}, {"IntlRo", 0x87}, {"IntlYen", 0x89},
			{"Semicolon", 0x33}, {"Quote", 0x34}, {"Backquote", 0x35},
			{"Comma", 0x36}, {"Period", 0x37}, {"Slash", 0x38}, {"CapsLock", 0x39},
			{"F1", 0x3A}, {"F2", 0x3B}, {"F3", 0x3C}, {"F4", 0x3D}, {"F5", 0x3E}, {"F6", 0x3F},
			{"F7", 0x40}, {"F8", 0x41}, {"F9", 0x42}, {"F10", 0x43}, {"F11", 0x44}, {"F12", 0x45},
			{"PrintScreen", 0x46}, {"ScrollLock", 0x47}, {"Pause", 0x48},
			{"Insert", 0x49}, {"Home", 0x4A}, {"PageUp", 0x4B},
			{"Delete", 0x4C}, {"End", 0x4D}, {"PageDown", 0x4E},
			{"ArrowRight", 0x4F}, {"ArrowLeft", 0x50}, {"ArrowDown", 0x51}, {"ArrowUp", 0x52},
			{"NumLock", 0x53},
			{"NumpadDivide", 0x54}, {"NumpadMultiply", 0x55}, {"NumpadSubtract", 0x56}, {"NumpadAdd", 0x57},
			{"Numpad1", 0x59}, {"Numpad2", 0x5A}, {"Numpad3", 0x5B}, {"Numpad4", 0x5C}, {"Numpad5", 0x5D},
			{"Numpad6", 0x5E}, {"Numpad7", 0x5F}, {"Numpad8", 0x60}, {"Numpad9", 0x61}, {"Numpad0", 0x62},
			{"NumpadDecimal", 0x63},
			{"ContextMenu", 0x65},
		};

		static double clamp01(double v)
		{
			return std::max(0.0, std::min(1.0, v));
		}

	} // namespace

	KvmInputEngine::KvmInputEngine(UsbKvmDevice *dev) : m_dev(dev) {}

	void KvmInputEngine::set_device(UsbKvmDevice *dev)
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		if (m_dev == dev)
			return;

		// Flush/release state on the previous device before detaching or switching.
		if (m_dev != nullptr) {
			reset_state_locked();
			send_keyboard_locked();
			send_mouse_locked(0);
		}

		m_dev = dev;
		reset_state_locked();
		if (m_dev != nullptr) {
			send_keyboard_locked();
			send_mouse_locked(0);
		}
	}

	bool KvmInputEngine::has_device() const
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		return m_dev != nullptr && m_dev->mcu() != nullptr;
	}

	void KvmInputEngine::reset_state_locked()
	{
		m_keys_pressed.clear();
		m_mod = Mod::NONE;
		m_buttons_pressed.clear();
	}

	void KvmInputEngine::release_device_state()
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		reset_state_locked();
		send_keyboard_locked();
		send_mouse_locked(0);
	}

	void KvmInputEngine::set_key_code(const std::string &code, bool pressed)
	{
		std::lock_guard<std::mutex> lk(m_mtx);

		using Mod = UsbKvmMcu::KeyboardReport::Modifier;
		Mod target_mod = Mod::NONE;
		if (code == "ShiftLeft" || code == "ShiftRight")
			target_mod = Mod::LEFTSHIFT;
		else if (code == "ControlLeft" || code == "ControlRight")
			target_mod = Mod::LEFTCTRL;
		else if (code == "AltLeft" || code == "AltRight")
			target_mod = Mod::LEFTALT;
		else if (code == "MetaLeft" || code == "MetaRight" || code == "OSLeft" || code == "OSRight")
			target_mod = Mod::LEFTGUI;

		if (target_mod != Mod::NONE) {
			if (pressed)
				m_mod |= target_mod;
			else
				m_mod &= ~target_mod;
			send_keyboard_locked();
			return;
		}

		auto it = g_usb_usage_by_code.find(code);
		if (it == g_usb_usage_by_code.end() || it->second == 0)
			return;

		uint8_t usage = it->second;
		if (usage == 135) // matches main_window.cpp underscore quirk
			usage = 45;

		if (pressed)
			m_keys_pressed.insert(usage);
		else
			m_keys_pressed.erase(usage);

		send_keyboard_locked();
	}

	void KvmInputEngine::clear_keys()
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		m_keys_pressed.clear();
		m_mod = Mod::NONE;
		send_keyboard_locked();
	}

	void KvmInputEngine::set_mouse_button(int button_num, bool pressed)
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		if (pressed)
			m_buttons_pressed.insert(button_num);
		else
			m_buttons_pressed.erase(button_num);
		send_mouse_locked(0);
	}

	void KvmInputEngine::set_mouse_pos(double norm_x, double norm_y)
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		m_cursor_x = clamp01(norm_x);
		m_cursor_y = clamp01(norm_y);
		send_mouse_locked(0);
	}

	void KvmInputEngine::move_mouse_rel(double dx, double dy)
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		m_cursor_x = clamp01(m_cursor_x + dx);
		m_cursor_y = clamp01(m_cursor_y + dy);
		send_mouse_locked(0);
	}

	void KvmInputEngine::send_scroll(int scroll_delta)
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		send_mouse_locked(static_cast<int8_t>(std::max(-127, std::min(127, scroll_delta))));
	}

	void KvmInputEngine::type_ascii_text(const std::string &text, int delay_ms)
	{
		for (unsigned char chr : text) {
			if (chr >= s_scancodes.size())
				continue;
			const auto &ki = s_scancodes.at(chr);

			{
				std::lock_guard<std::mutex> lk(m_mtx);
				auto *mcu = m_dev ? m_dev->mcu() : nullptr;
				if (!mcu)
					return;

				UsbKvmMcu::KeyboardReport report;
				report.keycode.at(0) = ki.scancode;
				report.mod = ki.mod;
				try {
					if (!mcu->send_report(report))
						return;
					if (!mcu->send_report(UsbKvmMcu::KeyboardReport{}))
						return;
				}
				catch (MsHal::IOError &e) {
					std::cerr << "IOError typing text: " << e.what() << std::endl;
					return;
				}
			}

			if (delay_ms > 0)
				std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
		}
	}

	void KvmInputEngine::release_all()
	{
		std::lock_guard<std::mutex> lk(m_mtx);
		reset_state_locked();
		send_keyboard_locked();
		send_mouse_locked(0);
	}

	void KvmInputEngine::send_keyboard_locked()
	{
		auto *mcu = m_dev ? m_dev->mcu() : nullptr;
		if (!mcu)
			return;

		UsbKvmMcu::KeyboardReport report;
		report.mod = m_mod;

		size_t i = 0;
		for (auto k : m_keys_pressed) {
			if (i >= report.keycode.size())
				break;
			report.keycode.at(i++) = k;
		}

		try {
			mcu->send_report(report);
		}
		catch (MsHal::IOError &e) {
			std::cerr << "IOError sending keyboard report: " << e.what() << std::endl;
		}
	}

	void KvmInputEngine::send_mouse_locked(int8_t vscroll)
	{
		auto *mcu = m_dev ? m_dev->mcu() : nullptr;
		if (!mcu)
			return;

		// Matches button numbers in UsbKvmAppWindow::send_mouse_report (1=left, 2=middle, 3=right, 8=back, 9=fwd)
		uint32_t mask = 0;
		for (int b : m_buttons_pressed) {
			if (b >= 0 && b < 32)
				mask |= (1u << b);
		}

		UsbKvmMcu::MouseReport report;
		if (mask & (1u << 1)) report.button |= Btn::LEFT;
		if (mask & (1u << 2)) report.button |= Btn::MIDDLE;
		if (mask & (1u << 3)) report.button |= Btn::RIGHT;
		if (mask & (1u << 8)) report.button |= Btn::BACKWARD;
		if (mask & (1u << 9)) report.button |= Btn::FORWARD;

		report.x = m_cursor_x;
		report.y = m_cursor_y;
		report.vscroll = vscroll;

		try {
			mcu->send_report(report);
		}
		catch (MsHal::IOError &e) {
			std::cerr << "IOError sending mouse report: " << e.what() << std::endl;
		}
	}

} // namespace usbkvm
