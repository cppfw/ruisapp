/*
ruisapp - ruis GUI adaptation layer

Copyright (C) 2016-2025  Ivan Gagis <igagis@gmail.com>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

/* ================ LICENSE END ================ */

/**
 * @brief ruis_probe - a command line client for the ruisapp probe server.
 *
 * Reads a tml document from stdin or from a file and sends it to a running
 * ruisapp application with the probe server enabled (see ruisapp/probe_server.hpp).
 *
 * The document may contain several top-level `run{...}` blocks. Each block is
 * sent separately: the client waits for the response to a block before sending
 * the next one, and all received `response{...}` tml documents are printed back
 * to stdout (one after another), after which the client exits.
 */

#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <clargs/parser.hpp>
#include <opros/wait_set.hpp>
#include <setka/address.hpp>
#include <setka/init_guard.hpp>
#include <setka/tcp_socket.hpp>
#include <tml/parser.hpp>
#include <tml/tree.hpp>
#include <utki/flags.hpp>
#include <utki/span.hpp>

#include "../version.hxx"

namespace {

// the default port the ruisapp probe server listens on,
// must be in sync with ruisapp::default_probe_port
constexpr uint16_t default_probe_port = 12555;

// the default IP address to connect to, localhost
constexpr const char* default_probe_ip = "127.0.0.1";

/**
 * @brief Incrementally parses the received tml data chunks.
 *
 * The class is the client side counterpart of the tml_run_parser used by the
 * probe server: it owns the tml::parser and the parser listener which builds
 * the tml tree on the fly. As soon as a top-level block (i.e. the
 * `response{...}` block sent by the probe server) is fully parsed it is moved
 * into the ready_top_level_nodes member.
 */
class tml_response_parser : public tml::listener
{
	// stack of forests used to build the tree on the fly
	std::vector<tml::forest> stack;

	// the tml tree (forest) under construction
	tml::forest cur_forest;

	// the tml parser used to incrementally parse the received data chunks
	tml::parser parser;

public:
	// the completed top-level nodes
	std::vector<tml::tree> ready_top_level_nodes;

	void on_string_parsed(std::string_view str, const tml::extra_info&) override;
	void on_children_parse_started(tml::location) override;
	void on_children_parse_finished(tml::location loc) override;

	// feed a chunk of received data to the parser
	void feed(utki::span<const uint8_t> data)
	{
		this->parser.parse_data_chunk(data, *this);
	}
};

void tml_response_parser::on_string_parsed(std::string_view str, const tml::extra_info&)
{
	this->cur_forest.emplace_back(str);
}

void tml_response_parser::on_children_parse_started(tml::location)
{
	this->stack.push_back(std::move(this->cur_forest));
}

void tml_response_parser::on_children_parse_finished(tml::location loc)
{
	if (this->stack.empty()) {
		throw std::invalid_argument("malformed tml received, unopened curly brace encountered");
	}

	this->stack.back().back().children = std::move(this->cur_forest);
	this->cur_forest = std::move(this->stack.back());
	this->stack.pop_back();

	if (this->stack.empty()) {
		// a top-level block has been fully parsed, move it to the ready list
		this->ready_top_level_nodes.push_back(std::move(this->cur_forest.back()));
		this->cur_forest.clear();
	}
}

/**
 * @brief The parsed command line options.
 */
struct settings {
	// the server address given as a positional argument, may be empty
	std::optional<std::string> address;
	// the --ip option value, overrides the ip in the address
	std::optional<std::string> ip;
	// the --port option value, overrides the port in the address
	std::optional<uint16_t> port;
	// the file to read the tml input from, in case no value is given the input
	// is read from stdin
	std::optional<std::string> input;
	// the connection/response timeout in seconds, in case no value is given
	// there is no timeout
	std::optional<uint32_t> timeout;
	// do not print error messages to stderr
	bool quiet = false;
	// print help and exit
	bool help = false;
	// print version and exit
	bool version = false;
};

/**
 * @brief Create the command line arguments parser and register all the
 * known arguments with it.
 * @param res - the settings object the argument handlers write the parsed
 * values to.
 * @return the configured parser.
 */
clargs::parser make_parser(settings& res)
{
	clargs::parser cli;

	cli.add(
		'i',
		"input",
		"read the tml input from <file> instead of stdin ('-' means stdin)",
		[&res](std::string_view val) {
			res.input = std::string(val);
		}
	);

	cli.add(
		't',
		"timeout",
		"connection/response timeout in seconds, infinite by default",
		[&res](std::string_view val) {
			try {
				res.timeout = static_cast<uint32_t>(std::stoul(std::string(val)));
			} catch (std::exception&) {
				throw std::invalid_argument("invalid timeout value: " + std::string(val));
			}
		}
	);

	cli.add('q', "quiet", "do not print connection errors/warnings to stderr", [&res]() {
		res.quiet = true;
	});

	cli.add('h', "help", "print this help and exit", [&res]() {
		res.help = true;
	});

	cli.add('V', "version", "print version and exit", [&res]() {
		res.version = true;
	});

	cli.add(
		"ip",
		"server ip address, overrides the address given as positional argument",
		[&res](std::string_view val) {
			res.ip = std::string(val);
		}
	);

	cli.add(
		"port",
		"server port, overrides the port in the address given as positional argument",
		[&res](std::string_view val) {
			try {
				const unsigned long p = std::stoul(std::string(val));
				if (p > UINT16_MAX) {
					throw std::out_of_range("");
				}
				res.port = static_cast<uint16_t>(p);
			} catch (std::exception&) {
				throw std::invalid_argument("invalid port value: " + std::string(val));
			}
		}
	);

	// the positional argument: the server address as IP or IP:port
	cli.add([&res](std::string_view val) {
		if (res.address) {
			throw std::invalid_argument("only one address argument is allowed");
		}
		res.address = std::string(val);
	});

	return cli;
}

/**
 * @brief Resolve the server address to connect to.
 * The positional address argument is parsed first (it may be empty, in which
 * case the default address 127.0.0.1:12555 is used), then the --ip and
 * --port options override the corresponding parts of it.
 */
setka::address resolve_address(const settings& s)
{
	setka::address res =
		s.address ? setka::address(s.address->c_str()) : setka::address(default_probe_ip, default_probe_port);

	if (s.ip) {
		res.host = setka::address::ip::parse(s.ip->c_str());
	}

	if (s.port) {
		res.port = *s.port;
	}

	if (res.port == 0) {
		throw std::invalid_argument(
			"no port specified, use the ADDRESS argument in the IP:port form or the --port option"
		);
	}

	return res;
}

/**
 * @brief Read all the data from the given input stream.
 */
std::string read_all(std::istream& is)
{
	std::ostringstream ss;

	ss << is.rdbuf();

	if (is.bad()) {
		throw std::runtime_error("failed to read input");
	}

	return ss.str();
}

/**
 * @brief Read the tml input.
 * Reads from the file given by the -i/--input option, or from stdin if no
 * input file is given or '-' is given as the input file.
 */
std::string read_input(const settings& s)
{
	if (!s.input || *s.input == "-") {
		return read_all(std::cin);
	}

	std::ifstream fi(*s.input, std::ios::binary);
	if (!fi) {
		throw std::runtime_error("failed to open input file: " + *s.input);
	}

	return read_all(fi);
}

/**
 * @brief Check whether a parsed tml top-level node value is empty or consists
 * of whitespace only.
 *
 * Text/whitespace top-level nodes carry no command; they are skipped when the
 * input blocks are sent one by one.
 */
bool is_whitespace(const tml::leaf& value)
{
	const auto& str = value.string;

	for (char c : str) {
		if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\v' && c != '\f') {
			return false;
		}
	}

	return true;
}

/**
 * @brief Wait for an event on the wait set respecting the timeout.
 * @param ws - the wait set to wait on.
 * @param timeout - the timeout in seconds, in case no timeout is given
 * `std::nullopt` should be passed, in which case the function waits
 * indefinitely.
 * @throw std::runtime_error - in case the timeout has elapsed before any
 * event happened on the wait set.
 */
void wait_for_event(opros::wait_set& ws, std::optional<uint32_t> timeout)
{
	if (!timeout) {
		// wait indefinitely
		ws.wait();
		return;
	}

	// the deadline to stop waiting at
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(*timeout);

	while (true) {
		const auto now = std::chrono::steady_clock::now();
		if (now >= deadline) {
			throw std::runtime_error("timed out");
		}

		const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
		// NOLINTNEXTLINE(cppcoreguidelines-narrowing-conversions)
		if (ws.wait(static_cast<uint32_t>(ms))) {
			// an event happened before the timeout elapsed
			return;
		}
	}
}

/**
 * @brief Send all the data to the server.
 */
void send_all(setka::tcp_socket& sock, opros::wait_set& ws, std::string_view data, std::optional<uint32_t> timeout)
{
	ws.add(sock, opros::ready::write, &sock);

	size_t sent = 0;
	while (sent < data.size()) {
		wait_for_event(ws, timeout);

		for (auto& ev : ws.get_triggered()) {
			if (ev.flags.get(opros::ready::error)) {
				throw std::runtime_error("connection error while sending data");
			}

			if (ev.flags.get(opros::ready::write)) {
				sent += sock.send(utki::to_uint8_t(data).subspan(sent));
			}
		}
	}
}

/**
 * @brief Receive the server response and parse it as tml.
 * @return the first fully parsed top-level tml node received from the server.
 * @throw std::runtime_error - in case the connection is closed by the peer
 * before a complete top-level tml node is received.
 */
tml::tree receive_response(setka::tcp_socket& sock, opros::wait_set& ws, std::optional<uint32_t> timeout)
{
	ws.change(sock, opros::ready::read, &sock);

	tml_response_parser parser;

	while (parser.ready_top_level_nodes.empty()) {
		wait_for_event(ws, timeout);

		bool connection_closed = true;

		for (auto& ev : ws.get_triggered()) {
			if (ev.flags.get(opros::ready::error)) {
				throw std::runtime_error("connection error while receiving data");
			}

			if (ev.flags.get(opros::ready::read)) {
				// the maximum number of bytes to receive in a single receive() call
				constexpr size_t receive_buffer_size = 0x1000; // 4kb

				// no need to initialize the receive buffer, the received data will
				// overwrite its contents
				// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
				std::array<uint8_t, receive_buffer_size> buf;

				while (size_t n = sock.receive(utki::make_span(buf))) {
					connection_closed = false;
					parser.feed(utki::make_span(buf.data(), n));
				}
			}
		}

		if (connection_closed && parser.ready_top_level_nodes.empty()) {
			throw std::runtime_error("connection closed by the server before the response was received");
		}
	}

	// NOTE: the wait set must be empty when the socket is destroyed, hence the
	// socket must be removed from the wait set here
	ws.remove(sock);

	return std::move(parser.ready_top_level_nodes.front());
}

/**
 * @brief Normalize the command line arguments.
 * The clargs library supports the --key=value form of long options with
 * values. For usability the space-separated --key value form of the long
 * options with values is also accepted, this function converts such options
 * to the --key=value form.
 */
std::vector<std::string> normalize_args(int argc, const char* const* argv)
{
	// the long options which take a value
	static constexpr std::array<std::string_view, 4> value_taking_long_keys =
		{"--input", "--timeout", "--ip", "--port"};

	const auto args = utki::make_span(argv, size_t(argc));

	std::vector<std::string> res;
	res.reserve(args.size());

	for (size_t i = 1; i < args.size(); ++i) {
		const std::string_view arg(args[i]);

		bool joined = false;
		for (auto& key : value_taking_long_keys) {
			if (arg == key && i + 1 < args.size()) {
				res.push_back(utki::cat(arg, "=", args[i + 1]));
				++i; // skip the value argument, it is already consumed
				joined = true;
				break;
			}
		}

		if (!joined) {
			res.emplace_back(arg);
		}
	}

	return res;
}

/**
 * @brief The main function body.
 * @return the exit code: 0 on success, non-zero on error.
 */
int run(int argc, const char* const* argv)
{
	settings s;

	{
		clargs::parser cli = make_parser(s);

		const std::vector<std::string> args = normalize_args(argc, argv);

		std::vector<std::string_view> sv_args;
		sv_args.reserve(args.size());
		for (auto& a : args) {
			sv_args.push_back(a);
		}

		cli.parse(utki::make_span(sv_args.data(), sv_args.size()));

		if (s.help) {
			std::cout << "Usage: ruis_probe [OPTIONS] [ADDRESS]" << std::endl << std::endl;
			std::cout << "Send a tml document to the ruisapp probe server and print the responses back." << std::endl
					  << std::endl;
			std::cout << "ADDRESS: the server address as IP or IP:port (default: " << default_probe_ip << ":"
					  << default_probe_port << ")." << std::endl;
			std::cout << std::endl;
			std::cout << "The tml document is read from stdin, or from a file with -i/--input." << std::endl;
			std::cout << std::endl;
			std::cout << "Options:" << std::endl;
			std::cout << cli.description();
			std::cout << std::endl;
			std::cout << "Examples:" << std::endl;
			std::cout << "  echo 'run{close{}}' | ruis_probe" << std::endl;
			std::cout << "  ruis_probe 192.168.1.50:12555 -i probe.tml" << std::endl;
			std::cout << "  printf 'run{get_size{} get_position{}}' | ruis_probe --port 12555" << std::endl;
			return 0;
		}

		if (s.version) {
			std::cout << "ruis_probe " << program_version << std::endl;
			return 0;
		}
	}

	try {
		const setka::address addr = resolve_address(s);

		// read the tml input
		const std::string input = read_input(s);

		if (input.empty()) {
			throw std::invalid_argument("no input given, pipe a tml document to stdin or use -i/--input");
		}

		// Parse the input into top-level nodes. The document may contain several
		// run{} blocks; they are sent one by one, waiting for the response to each
		// block before sending the next one (this is the probe protocol contract,
		// see doc/probe.md). Text/whitespace nodes between the blocks carry no
		// command and are skipped.
		const tml::forest input_nodes = tml::read(input);

		bool has_command = false;
		for (const auto& node : input_nodes) {
			if (!is_whitespace(node.value)) {
				has_command = true;
				break;
			}
		}

		if (!has_command) {
			throw std::invalid_argument("no input given, pipe a tml document to stdin or use -i/--input");
		}

		// the setka sockets library initialization guard must be alive for the
		// whole lifetime of the sockets
		const std::shared_ptr<utki::destructable> setka_init_guard = setka::get_init_guard_reference();

		setka::tcp_socket sock(addr);

		opros::wait_set ws(1);

		try {
			for (const auto& node : input_nodes) {
				// skip text/whitespace nodes between the blocks - they are not commands
				if (is_whitespace(node.value)) {
					continue;
				}

				// send one block and wait for its response before sending the next one
				const std::string block = tml::to_string(node);
				send_all(sock, ws, block, s.timeout);

				const tml::tree response = receive_response(sock, ws, s.timeout);

				// print the response back to stdout as-is
				std::cout << tml::to_string(response) << std::endl;
			}
		} catch (...) {
			// make sure the wait set is empty in case of an error, otherwise the
			// wait set destructor will trigger an assert
			if (ws.size() != 0) {
				ws.remove(sock);
			}

			throw;
		}

		return 0;
	} catch (std::exception& e) {
		if (!s.quiet) {
			std::cerr << "ruis_probe: error: " << e.what() << std::endl;
		}
		return 1;
	}
}

} // namespace

// unexpected exceptions are not caught
// NOLINTNEXTLINE(bugprone-exception-escape)
int main(int argc, const char* const* argv)
{
	return run(argc, argv);
}