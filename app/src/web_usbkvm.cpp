#include "web_usbkvm_input_engine.hpp"
#include "usbkvm_device.hpp"
#include "web_index_html.hpp"

#include <glib.h>
#include <glibmm/checksum.h>
#include <hidapi.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

namespace {

#ifdef _WIN32
	using socket_t = SOCKET;
	static constexpr socket_t kInvalidSocket = INVALID_SOCKET;
	static void close_socket(socket_t s) { ::closesocket(s); }
	static int recv_socket(socket_t s, void *buf, int len) { return ::recv(s, static_cast<char *>(buf), len, 0); }
	static int send_socket(socket_t s, const void *buf, int len) { return ::send(s, static_cast<const char *>(buf), len, 0); }

	struct WinsockGuard {
		WinsockGuard() {
			WSADATA wsa{};
			::WSAStartup(MAKEWORD(2, 2), &wsa);
		}
		~WinsockGuard() { ::WSACleanup(); }
	};
#else
	using socket_t = int;
	static constexpr socket_t kInvalidSocket = -1;
	static void close_socket(socket_t s) { ::close(s); }
	static ssize_t recv_socket(socket_t s, void *buf, size_t len) { return ::recv(s, buf, len, 0); }
	static ssize_t send_socket(socket_t s, const void *buf, size_t len) { return ::send(s, buf, len, 0); }
#endif

	struct HidEndpointCandidate {
		std::string path;
		std::string product;
		std::string manufacturer;
		std::string serial;
		int interface_number = -1;
	};

	struct ChosenDeviceSpec {
		std::string label;
		std::string device_id;
		int index = 0;
	};

	static std::string wide_to_utf8(const wchar_t *ws)
	{
		if (!ws || !*ws) return {};
		gchar *utf8 = g_utf16_to_utf8(reinterpret_cast<const gunichar2 *>(ws), -1, nullptr, nullptr, nullptr);
		if (!utf8) return {};
		std::string out(utf8);
		g_free(utf8);
		return out;
	}

	static std::string to_lower(std::string s)
	{
		for (char &c : s) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		return s;
	}

	static std::vector<HidEndpointCandidate> enumerate_hid_endpoints()
	{
		hid_device_info *devs = hid_enumerate(0x534d, 0x2109);
		std::vector<HidEndpointCandidate> out;
		std::set<std::string> seen_paths;

		for (hid_device_info *cur = devs; cur != nullptr; cur = cur->next) {
			if (!cur->path || !*cur->path) continue;
			std::string path(cur->path);
			if (!seen_paths.insert(path).second) continue;

			HidEndpointCandidate cand;
			cand.path = std::move(path);
			cand.product = wide_to_utf8(cur->product_string);
			cand.manufacturer = wide_to_utf8(cur->manufacturer_string);
			cand.serial = wide_to_utf8(cur->serial_number);
			cand.interface_number = cur->interface_number;
			out.push_back(std::move(cand));
		}

		hid_free_enumeration(devs);
		return out;
	}

	// Resolves the HID endpoint path for the device chosen by the UI.
	static bool resolve_hid_endpoint_for_device(const ChosenDeviceSpec &spec, HidEndpointCandidate &resolved)
	{
		auto candidates = enumerate_hid_endpoints();
		if (candidates.empty()) {
			return false;
		}

		std::string lower_label = to_lower(spec.label);
		int best_score = -1000000;
		size_t best_idx = 0;

		for (size_t i = 0; i < candidates.size(); ++i) {
			const auto &c = candidates[i];
			int score = 0;

			// Prefer MCU / control interface when multiple HID interfaces exist per USBKVM.
			if (c.interface_number == 0) score += 15;
			else if (c.interface_number > 0) score += 5;

			if (!c.serial.empty() && !lower_label.empty()) {
				std::string lower_serial = to_lower(c.serial);
				if (lower_label.find(lower_serial) != std::string::npos) {
					score += 200;
				}
			}

			if (!c.product.empty() && !lower_label.empty()) {
				std::string lower_prod = to_lower(c.product);
				if (lower_label.find(lower_prod) != std::string::npos ||
					lower_prod.find(lower_label) != std::string::npos) {
					score += 80;
				}
			}

			if (lower_label.find("usbkvm") != std::string::npos &&
				to_lower(c.product).find("usbkvm") != std::string::npos) {
				score += 40;
			}

			if (lower_label.find("ms2109") != std::string::npos) {
				score += 20;
			}

			// Tie-breaker: align with the chosen device index when multiple endpoints exist.
			if (spec.index >= 0) {
				int dist = std::abs(static_cast<int>(i) - spec.index);
				score -= dist * 10;
			}

			if (score > best_score) {
				best_score = score;
				best_idx = i;
			}
		}

		resolved = candidates[best_idx];
		return true;
	}

	class DeviceSessionManager {
	public:
		explicit DeviceSessionManager(usbkvm::KvmInputEngine &engine) : m_engine(engine) {}

		struct StatusSnapshot {
			bool connected = false;
			std::string chosen_label;
			std::string resolved_endpoint;
			std::string version;
			bool in_bootloader = false;
			std::string error;
		};

		StatusSnapshot connect_for_chosen_device(const ChosenDeviceSpec &spec)
		{
			std::lock_guard<std::mutex> lk(m_mtx);
			StatusSnapshot snap;
			snap.chosen_label = spec.label;

			HidEndpointCandidate endpoint;
			if (!resolve_hid_endpoint_for_device(spec, endpoint)) {
				disconnect_locked();
				snap.error = "No matching USBKVM HID endpoint found (VID 534d, PID 2109)";
				return snap;
			}
			snap.resolved_endpoint = endpoint.path;

			if (m_dev && m_active_endpoint == endpoint.path && m_dev->mcu()) {
				try {
					auto info = m_dev->mcu()->get_info();
					m_chosen_label = spec.label;
					snap.connected = true;
					snap.version = info.version;
					snap.in_bootloader = info.in_bootloader;
					return snap;
				} catch (...) {
					disconnect_locked();
				}
			} else {
				disconnect_locked();
			}

			try {
				auto dev = std::make_unique<usbkvm::UsbKvmDevice>(endpoint.path);
				if (!dev->mcu()) {
					snap.error = "Failed to initialize USBKVM MCU on endpoint " + endpoint.path;
					return snap;
				}

				auto info = dev->mcu()->get_info();
				if (info.in_bootloader) {
					dev->mcu()->boot_start_app();
					std::this_thread::sleep_for(std::chrono::milliseconds(500));
					info = dev->mcu()->get_info();
				}

				m_dev = std::move(dev);
				m_active_endpoint = endpoint.path;
				m_chosen_label = spec.label;
				m_engine.set_device(m_dev.get());

				snap.connected = true;
				snap.version = info.version;
				snap.in_bootloader = info.in_bootloader;
				std::cout << "Chosen device \"" << m_chosen_label << "\" -> HID endpoint: "
						  << m_active_endpoint << " (MCU version " << info.version << ")\n";
			} catch (const std::exception &e) {
				disconnect_locked();
				snap.error = e.what();
			} catch (...) {
				disconnect_locked();
				snap.error = "Unknown error opening resolved USBKVM HID endpoint";
			}

			return snap;
		}

		StatusSnapshot release_device()
		{
			std::lock_guard<std::mutex> lk(m_mtx);
			disconnect_locked();
			return StatusSnapshot{};
		}

		StatusSnapshot status() const
		{
			std::lock_guard<std::mutex> lk(m_mtx);
			StatusSnapshot snap;
			snap.chosen_label = m_chosen_label;
			snap.resolved_endpoint = m_active_endpoint;
			if (m_dev && m_dev->mcu()) {
				snap.connected = true;
				try {
					auto info = m_dev->mcu()->get_info();
					snap.version = info.version;
					snap.in_bootloader = info.in_bootloader;
				} catch (const std::exception &e) {
					snap.error = e.what();
				}
			}
			return snap;
		}

	private:
		void disconnect_locked()
		{
			if (!m_active_endpoint.empty()) {
				std::cout << "Releasing USBKVM HID endpoint: " << m_active_endpoint << "\n";
			}
			m_engine.set_device(nullptr);
			m_dev.reset();
			m_active_endpoint.clear();
			m_chosen_label.clear();
		}

		mutable std::mutex m_mtx;
		usbkvm::KvmInputEngine &m_engine;
		std::unique_ptr<usbkvm::UsbKvmDevice> m_dev;
		std::string m_active_endpoint;
		std::string m_chosen_label;
	};

	static std::string ws_accept_key(const std::string &sec_key)
	{
		std::string comb = sec_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
		std::string hex_sha1 = Glib::Checksum::compute_checksum(Glib::Checksum::CHECKSUM_SHA1, comb);

		uint8_t raw[20];
		for (size_t i = 0; i < 20; ++i) {
			raw[i] = static_cast<uint8_t>(std::stoul(hex_sha1.substr(i * 2, 2), nullptr, 16));
		}

		gchar *b64 = g_base64_encode(raw, sizeof(raw));
		std::string out(b64 ? b64 : "");
		g_free(b64);
		return out;
	}

	static std::string extract_str(const std::string &j, const std::string &key)
	{
		std::string pat = "\"" + key + "\"";
		auto p = j.find(pat);
		if (p == std::string::npos) return {};
		p = j.find(':', p + pat.size());
		if (p == std::string::npos) return {};
		p = j.find('"', p + 1);
		if (p == std::string::npos) return {};
		std::string out;
		for (size_t i = p + 1; i < j.size(); ++i) {
			char c = j[i];
			if (c == '\\' && i + 1 < j.size()) {
				char n = j[++i];
				if (n == 'n') out.push_back('\n');
				else if (n == 'r') out.push_back('\r');
				else if (n == 't') out.push_back('\t');
				else out.push_back(n);
			} else if (c == '"') {
				break;
			} else {
				out.push_back(c);
			}
		}
		return out;
	}

	static int extract_int(const std::string &j, const std::string &key, int def = 0)
	{
		std::string pat = "\"" + key + "\"";
		auto p = j.find(pat);
		if (p == std::string::npos) return def;
		p = j.find(':', p + pat.size());
		if (p == std::string::npos) return def;
		while (p + 1 < j.size() && (j[p + 1] == ' ' || j[p + 1] == '\t')) ++p;
		try { return std::stoi(j.substr(p + 1)); } catch (...) { return def; }
	}

	static double extract_double(const std::string &j, const std::string &key, double def = 0.0)
	{
		std::string pat = "\"" + key + "\"";
		auto p = j.find(pat);
		if (p == std::string::npos) return def;
		p = j.find(':', p + pat.size());
		if (p == std::string::npos) return def;
		while (p + 1 < j.size() && (j[p + 1] == ' ' || j[p + 1] == '\t')) ++p;
		try { return std::stod(j.substr(p + 1)); } catch (...) { return def; }
	}

	static bool extract_bool(const std::string &j, const std::string &key, bool def = false)
	{
		std::string pat = "\"" + key + "\"";
		auto p = j.find(pat);
		if (p == std::string::npos) return def;
		p = j.find(':', p + pat.size());
		if (p == std::string::npos) return def;
		auto rest = j.substr(p + 1);
		if (rest.find("true") < rest.find(',')) return true;
		if (rest.find("false") < rest.find(',')) return false;
		return def;
	}

	static void handle_msg(usbkvm::KvmInputEngine &engine, DeviceSessionManager &sessions, const std::string &msg)
	{
		std::string type = extract_str(msg, "type");
		if (type == "select_video_device") {
			ChosenDeviceSpec spec;
			spec.label = extract_str(msg, "label");
			spec.device_id = extract_str(msg, "deviceId");
			spec.index = extract_int(msg, "index", 0);
			auto st = sessions.connect_for_chosen_device(spec);
		} else if (type == "key") {
			engine.set_key_code(extract_str(msg, "code"), extract_bool(msg, "down", false));
		} else if (type == "mouse_move") {
			engine.set_mouse_pos(extract_double(msg, "x", 0.0),
								 extract_double(msg, "y", 0.0));
		} else if (type == "mouse_move_rel") {
			engine.move_mouse_rel(extract_double(msg, "dx", 0.0),
								  extract_double(msg, "dy", 0.0));
		} else if (type == "mouse_button") {
			engine.set_mouse_button(extract_int(msg, "button", 1),
									extract_bool(msg, "down", false));
		} else if (type == "mouse_wheel") {
			engine.send_scroll(extract_int(msg, "delta", 0));
		} else if (type == "paste") {
			engine.type_ascii_text(extract_str(msg, "text"),
								   extract_int(msg, "delayMs", 25));
		} else if (type == "release_all") {
			engine.release_all();
		}
	}

	static bool recv_exact(socket_t fd, uint8_t *buf, size_t n)
	{
		size_t got = 0;
		while (got < n) {
			auto r = recv_socket(fd, buf + got, static_cast<int>(n - got));
			if (r <= 0) return false;
			got += size_t(r);
		}
		return true;
	}

	static void send_all(socket_t fd, const void *data, size_t len)
	{
		const auto *p = static_cast<const uint8_t *>(data);
		size_t sent = 0;
		while (sent < len) {
			auto n = send_socket(fd, p + sent, static_cast<int>(len - sent));
			if (n <= 0) break;
			sent += size_t(n);
		}
	}

	static void serve_client(socket_t client_fd, usbkvm::KvmInputEngine &engine, DeviceSessionManager &sessions)
	{
		char req_buf[4096];
		auto n = recv_socket(client_fd, req_buf, static_cast<int>(sizeof(req_buf) - 1));
		if (n <= 0) { close_socket(client_fd); return; }
		req_buf[n] = '\0';
		std::string req(req_buf);

		std::string key_hdr = "Sec-WebSocket-Key:";
		auto kp = req.find(key_hdr);
		if (kp == std::string::npos) {
			std::string body(kIndexHtml);
			std::string hdr =
			"HTTP/1.1 200 OK\r\n"
			"Content-Type: text/html; charset=utf-8\r\n"
			"Content-Length: " + std::to_string(body.size()) + "\r\n"
			"Connection: close\r\n\r\n";
			send_all(client_fd, hdr.data(), hdr.size());
			send_all(client_fd, body.data(), body.size());
			close_socket(client_fd);
			return;
		}

		kp += key_hdr.size();
		while (kp < req.size() && (req[kp] == ' ' || req[kp] == '\t')) ++kp;
		auto ke = req.find("\r\n", kp);
		std::string sec_key = req.substr(kp, ke - kp);

		std::string resp =
		"HTTP/1.1 101 Switching Protocols\r\n"
		"Upgrade: websocket\r\n"
		"Connection: Upgrade\r\n"
		"Sec-WebSocket-Accept: " + ws_accept_key(sec_key) + "\r\n\r\n";
		send_all(client_fd, resp.data(), resp.size());

		while (true) {
			uint8_t hdr[2];
			if (!recv_exact(client_fd, hdr, 2)) break;
			uint8_t opcode = hdr[0] & 0x0F;
			bool masked = (hdr[1] & 0x80) != 0;
			uint64_t plen = hdr[1] & 0x7F;
			if (plen == 126) {
				uint8_t ext[2];
				if (!recv_exact(client_fd, ext, 2)) break;
				plen = (uint64_t(ext[0]) << 8) | uint64_t(ext[1]);
			} else if (plen == 127) {
				uint8_t ext[8];
				if (!recv_exact(client_fd, ext, 8)) break;
				plen = 0;
				for (int i = 0; i < 8; ++i) plen = (plen << 8) | uint64_t(ext[i]);
			}
			uint8_t mask_key[4] = {0};
			if (masked && !recv_exact(client_fd, mask_key, 4)) break;

			std::string payload(size_t(plen), '\0');
			if (plen > 0 && !recv_exact(client_fd, reinterpret_cast<uint8_t *>(payload.data()), size_t(plen))) break;
			if (masked) {
				for (size_t i = 0; i < payload.size(); ++i) {
					payload[i] ^= mask_key[i % 4];
				}
			}

			if (opcode == 0x8) break;
			if (opcode == 0x9) {
				uint8_t pong[2] = {0x8A, 0x00};
				send_all(client_fd, pong, 2);
				continue;
			}
			if (opcode == 0x1) {
				handle_msg(engine, sessions, payload);
			}
		}

		engine.release_device_state();
		close_socket(client_fd);
	}

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
	WinsockGuard winsock_guard;
#endif
	int port = 8765;
	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
	}

	usbkvm::KvmInputEngine engine(nullptr);
	DeviceSessionManager sessions(engine);

	socket_t srv = ::socket(AF_INET, SOCK_STREAM, 0);
	if (srv == kInvalidSocket) {
		std::perror("socket");
		return 1;
	}
#ifdef _WIN32
	char opt = 1;
#else
	int opt = 1;
#endif
	::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = htons(uint16_t(port));
	if (::bind(srv, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || ::listen(srv, 8) != 0) {
		std::perror("bind/listen");
		close_socket(srv);
		return 1;
	}

	std::cout << "Web UI & WebSocket bridge listening on http://127.0.0.1:" << port << "\n";
	while (true) {
		socket_t client_fd = ::accept(srv, nullptr, nullptr);
		if (client_fd != kInvalidSocket) {
			std::thread(serve_client, client_fd, std::ref(engine), std::ref(sessions)).detach();
		}
	}
}