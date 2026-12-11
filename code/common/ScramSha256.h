/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

#ifndef COMMON_SCRAM_SHA256_H_
#define COMMON_SCRAM_SHA256_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace scram
{

constexpr std::uint32_t DEFAULT_ITERATIONS = 4096U;
constexpr std::uint32_t MAX_ITERATIONS = 1000000U;
constexpr std::size_t KEY_SIZE = 32U;
constexpr std::size_t SALT_SIZE = 16U;

// SCRAM-SHA-256 verifier. All binary values are base64 encoded in salt,
// storedKey and serverKey. No reusable password is retained.
struct Verifier
{
	std::string salt;
	std::uint32_t iterations = DEFAULT_ITERATIONS;
	std::string storedKey; // base64(H(HMAC(SaltedPassword, "Client Key")))
	std::string serverKey; // base64(HMAC(SaltedPassword, "Server Key"))
};

std::string base64Encode(const std::uint8_t * data, std::size_t length);
std::string base64Encode(const std::string & data);
std::vector<std::uint8_t> base64Decode(const std::string & data);

// RFC 4013 SASLprep. Throws std::invalid_argument for invalid input.
std::string saslPrepare(const std::string & input);

// RFC 5802 / RFC 7677 SCRAM-SHA-256, with no channel binding.
// Throws std::invalid_argument or std::runtime_error on invalid input or
// cryptographic setup failure.
Verifier makeVerifier(const std::string & password,
		std::uint32_t iterations = DEFAULT_ITERATIONS);
Verifier makeVerifierWithSalt(const std::string & password,
		const std::vector<std::uint8_t> & salt,
		std::uint32_t iterations = DEFAULT_ITERATIONS);
std::string generateNonce();

class ClientSession
{
public:
	ClientSession(const std::string & user, const std::string & password,
			const std::string & clientNonce = "");
	~ClientSession();

	const std::string & user() const;
	const std::string & clientNonce() const;
	const std::string & clientFirstBare() const;

	// combinedNonce is server-first's r value; salt is base64 encoded;
	// iterations is server-first's i value. Returns base64(ClientProof).
	std::string clientFinalProof(const std::string & combinedNonce,
			const std::string & saltBase64, std::uint32_t iterations);

	// serverSignature is base64(ServerSignature) from server-final.
	bool verifyServerFinal(const std::string & serverSignatureBase64) const;

private:
	std::string user_;
	std::string password_;
	std::string clientNonce_;
	std::string clientFirstBare_;
	std::string serverFirst_;
	std::string clientFinalWithoutProof_;
	std::string authMessage_;
	std::array<std::uint8_t, KEY_SIZE> expectedServerSignature_ {};
	bool expectedServerSignatureValid_ = false;
};

class ServerSession
{
public:
	ServerSession(const std::string & user, const std::string & clientNonce,
			const Verifier & verifier, const std::string & serverNonce = "");
	~ServerSession();

	const std::string & combinedNonce() const;
	const std::string & saltBase64() const;
	std::uint32_t iterations() const;
	const std::string & serverFirstMessage() const;

	bool verifyClientFinal(const std::string & combinedNonce,
			const std::string & clientProofBase64);
	std::string serverSignatureBase64() const;

	const std::string & user() const;

private:
	std::string user_;
	std::string combinedNonce_;
	std::string clientFirstBare_;
	std::string serverFirst_;
	std::string saltBase64_;
	std::uint32_t iterations_ = DEFAULT_ITERATIONS;
	std::array<std::uint8_t, KEY_SIZE> storedKey_ {};
	std::array<std::uint8_t, KEY_SIZE> serverKey_ {};
	std::array<std::uint8_t, KEY_SIZE> serverSignature_ {};
	bool verified_ = false;
};

}

#endif /* COMMON_SCRAM_SHA256_H_ */
