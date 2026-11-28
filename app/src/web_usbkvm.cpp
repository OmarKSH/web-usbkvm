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

} // namespace

namespace {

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

	static std::string find_usbkvm_hid_path()
	{
		hid_device_info *devs = hid_enumerate(0x534d, 0x2109);
		std::string chosen;
		for (hid_device_info *cur = devs; cur != nullptr; cur = cur->next) {
			if (cur->path) {
				chosen = cur->path;
				if (cur->product_string && std::wstring(cur->product_string) == L"USBKVM") {
					break;
				}
			}
		}
		hid_free_enumeration(devs);
		return chosen;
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

	static void handle_msg(usbkvm::KvmInputEngine &engine, const std::string &msg)
	{
		std::string type = extract_str(msg, "type");
		//std::cout << "Message: " << msg << '\n';
		if (type == "key") {
			engine.set_key_code(extract_str(msg, "code"), extract_bool(msg, "down", false));
		} else if (type == "mouse_move") {
			engine.set_mouse_pos(extract_double(msg, "x", 0.0),
								 extract_double(msg, "y", 0.0));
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

	static void serve_client(socket_t client_fd, usbkvm::KvmInputEngine &engine)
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
				handle_msg(engine, payload);
			}
		}

		engine.release_all();
		close_socket(client_fd);
	}

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
	WinsockGuard winsock_guard;
#endif
	std::string hid_path;
	int port = 8765;
	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--hid-path" && i + 1 < argc) hid_path = argv[++i];
		else if (arg == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
	}

	if (hid_path.empty()) {
		hid_path = find_usbkvm_hid_path();
	}
	if (hid_path.empty()) {
		std::cerr << "Could not find USBKVM HID device (VID 534d, PID 2109)\n";
		return 1;
	}

	std::cout << "Opening USBKVM at: " << hid_path << "\n";
	usbkvm::UsbKvmDevice dev(hid_path);
	while(1) {
		auto info = dev.mcu()->get_info();
		if (!info.in_bootloader) {
			std::cout << "MCU Version: " << info.version << "\n";
			std::cout << "MCU in bootloader: " << info.in_bootloader << "\n";
			break;
		}
		std::cout << "MCU in bootloader!" << "\n";
		dev.mcu()->boot_start_app();
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}
	usbkvm::KvmInputEngine engine(dev);

	socket_t srv = ::socket(AF_INET, SOCK_STREAM, 0);
	if (srv == kInvalidSocket) {
		std::perror("socket");
		return 1;
	}
#ifdef _WIN32
	char opt = 1;
	::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#else
	int opt = 1;
	::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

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
			std::thread(serve_client, client_fd, std::ref(engine)).detach();
		}
	}
}
