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

#include "ScramSha256.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <unicode/usprep.h>
#include <unicode/ustring.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <stdexcept>

namespace scram
{
namespace
{

constexpr const char * CLIENT_KEY = "Client Key";
constexpr const char * SERVER_KEY = "Server Key";
constexpr const char * CHANNEL_BINDING_BASE64 = "biws"; // base64("n,,")

using ByteArray32 = std::array<std::uint8_t, KEY_SIZE>;

void validateIterations(std::uint32_t iterations)
{
	if (iterations == 0U || iterations > MAX_ITERATIONS)
	{
		throw std::invalid_argument("SCRAM iteration count is out of range");
	}
}

void validateNoncePart(const std::string & nonce, const char * name)
{
	if (nonce.empty())
	{
		throw std::invalid_argument(std::string("SCRAM ") + name + " is empty");
	}

	for (const unsigned char c : nonce)
	{
		// RFC 5802 printable = %x21-2B / %x2D-7E; comma is excluded.
		if (c < 0x21U || c > 0x7eU || c == ',')
		{
			throw std::invalid_argument(std::string("SCRAM ") + name
					+ " contains an invalid character");
		}
	}
}

std::string escapeName(const std::string & name)
{
	std::string escaped;
	escaped.reserve(name.size());
	for (const char c : name)
	{
		if (c == '=')
		{
			escaped += "=3D";
		}
		else if (c == ',')
		{
			escaped += "=2C";
		}
		else
		{
			escaped += c;
		}
	}
	return escaped;
}

ByteArray32 sha256(const std::uint8_t * data, std::size_t length)
{
	ByteArray32 output {};
	if (data == nullptr && length != 0U)
	{
		throw std::invalid_argument("SHA-256 input is null");
	}

	if (SHA256(data, length, output.data()) == nullptr)
	{
		throw std::runtime_error("SHA-256 failed");
	}
	return output;
}

ByteArray32 hmacSha256(const std::uint8_t * key, std::size_t keyLength,
		const std::uint8_t * data, std::size_t dataLength)
{
	if (key == nullptr && keyLength != 0U)
	{
		throw std::invalid_argument("HMAC key is null");
	}
	if (data == nullptr && dataLength != 0U)
	{
		throw std::invalid_argument("HMAC data is null");
	}
	if (keyLength > static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		throw std::invalid_argument("HMAC key is too large");
	}

	ByteArray32 output {};
	unsigned int outputLength = 0U;
	const unsigned char empty = 0U;
	const unsigned char * keyPtr = keyLength == 0U ? &empty : key;
	const unsigned char * dataPtr = dataLength == 0U ? &empty : data;

	if (HMAC(EVP_sha256(), keyPtr, static_cast<int>(keyLength), dataPtr,
			dataLength, output.data(), &outputLength) == nullptr)
	{
		throw std::runtime_error("HMAC-SHA-256 failed");
	}
	if (outputLength != KEY_SIZE)
	{
		throw std::runtime_error("Unexpected HMAC-SHA-256 output length");
	}
	return output;
}

ByteArray32 hmacSha256(const ByteArray32 & key, const std::string & data)
{
	return hmacSha256(key.data(), key.size(),
			reinterpret_cast<const std::uint8_t *>(data.data()), data.size());
}

ByteArray32 saltedPassword(const std::string & password,
		const std::vector<std::uint8_t> & salt, std::uint32_t iterations)
{
	validateIterations(iterations);
	if (password.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		throw std::invalid_argument("SCRAM password is too large");
	}
	if (salt.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		throw std::invalid_argument("SCRAM salt is too large");
	}

	ByteArray32 output {};
	const char * passwordPtr = password.empty() ? "" : password.data();
	const unsigned char * saltPtr = salt.empty()
			? reinterpret_cast<const unsigned char *>("")
			: salt.data();

	if (PKCS5_PBKDF2_HMAC(passwordPtr, static_cast<int>(password.size()), saltPtr,
			static_cast<int>(salt.size()), static_cast<int>(iterations), EVP_sha256(),
			static_cast<int>(output.size()), output.data()) != 1)
	{
		throw std::runtime_error("PBKDF2-HMAC-SHA-256 failed");
	}
	return output;
}

/*****************************************************************************/
struct DerivedKeys
{
	ByteArray32 clientKey {};
	ByteArray32 storedKey {};
	ByteArray32 serverKey {};

	~DerivedKeys()
	{
		OPENSSL_cleanse(clientKey.data(), clientKey.size());
		OPENSSL_cleanse(storedKey.data(), storedKey.size());
		OPENSSL_cleanse(serverKey.data(), serverKey.size());
	}
};

DerivedKeys deriveVerifierKeys(const std::string &password,
		const std::vector<std::uint8_t> &salt, std::uint32_t iterations)
{
	ByteArray32 salted = saltedPassword(password, salt, iterations);
	DerivedKeys keys;
	keys.clientKey = hmacSha256(salted, CLIENT_KEY);
	keys.storedKey = sha256(keys.clientKey.data(), keys.clientKey.size());
	keys.serverKey = hmacSha256(salted, SERVER_KEY);
	OPENSSL_cleanse(salted.data(), salted.size());
	return keys;
}

bool constantTimeEqual(const std::uint8_t * left, const std::uint8_t * right,
		std::size_t length)
{
	if (left == nullptr || right == nullptr)
	{
		return false;
	}
	return CRYPTO_memcmp(left, right, length) == 0;
}

bool constantTimeEqual(const ByteArray32 & left, const ByteArray32 & right)
{
	return constantTimeEqual(left.data(), right.data(), left.size());
}

bool constantTimeEqual(const std::vector<std::uint8_t> & left,
		const std::vector<std::uint8_t> & right)
{
	if (left.size() != right.size())
	{
		return false;
	}
	if (left.empty())
	{
		return true;
	}
	return constantTimeEqual(left.data(), right.data(), left.size());
}

struct UStringPrepProfileDeleter
{
	void operator()(UStringPrepProfile * profile) const
	{
		if (profile != nullptr)
		{
			usprep_close(profile);
		}
	}
};

std::vector<UChar> utf8ToUtf16(const std::string & input)
{
	if (input.find('\0') != std::string::npos)
	{
		throw std::invalid_argument("SCRAM strings cannot contain NUL");
	}
	if (input.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
	{
		throw std::invalid_argument("SCRAM string is too large");
	}

	UErrorCode error = U_ZERO_ERROR;
	std::int32_t required = 0;
	const std::int32_t inputLength = static_cast<std::int32_t>(input.size());
	u_strFromUTF8(nullptr, 0, &required, input.data(), inputLength, &error);
	if (error != U_BUFFER_OVERFLOW_ERROR && U_FAILURE(error))
	{
		throw std::invalid_argument("SCRAM input is not valid UTF-8");
	}
	if (required <= 0)
	{
		return {};
	}

	error = U_ZERO_ERROR;
	std::vector<UChar> output(static_cast<std::size_t>(required));
	std::int32_t actual = 0;
	u_strFromUTF8(output.data(), required, &actual, input.data(), inputLength, &error);
	if (U_FAILURE(error))
	{
		throw std::invalid_argument("SCRAM input is not valid UTF-8");
	}
	output.resize(static_cast<std::size_t>(actual));
	return output;
}

std::string utf16ToUtf8(const UChar * input, std::int32_t inputLength)
{
	if (inputLength <= 0)
	{
		return {};
	}

	UErrorCode error = U_ZERO_ERROR;
	std::int32_t required = 0;
	u_strToUTF8(nullptr, 0, &required, input, inputLength, &error);
	if (error != U_BUFFER_OVERFLOW_ERROR && U_FAILURE(error))
	{
		throw std::invalid_argument("SASLprep produced invalid Unicode");
	}

	error = U_ZERO_ERROR;
	std::string output(static_cast<std::size_t>(required), '\0');
	std::int32_t actual = 0;
	u_strToUTF8(&output[0], required, &actual, input, inputLength, &error);
	if (U_FAILURE(error))
	{
		throw std::invalid_argument("SASLprep produced invalid Unicode");
	}
	output.resize(static_cast<std::size_t>(actual));
	return output;
}

} // namespace

std::string base64Encode(const std::uint8_t * data, std::size_t length)
{
	if (data == nullptr && length != 0U)
	{
		throw std::invalid_argument("Base64 input is null");
	}
	if (length > static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		throw std::invalid_argument("Base64 input is too large");
	}

	const unsigned char empty = 0U;
	const unsigned char * input = length == 0U ? &empty : data;
	std::string output(4U * ((length + 2U) / 3U), '\0');
	const int outputLength = EVP_EncodeBlock(
			reinterpret_cast<unsigned char *>(&output[0]), input,
			static_cast<int>(length));
	if (outputLength < 0)
	{
		throw std::runtime_error("Base64 encoding failed");
	}
	output.resize(static_cast<std::size_t>(outputLength));
	return output;
}

std::string base64Encode(const std::string & data)
{
	return base64Encode(reinterpret_cast<const std::uint8_t *>(data.data()), data.size());
}

std::vector<std::uint8_t> base64Decode(const std::string & data)
{
	if (data.empty())
	{
		return {};
	}
	if (data.size() % 4U != 0U || data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
	{
		throw std::invalid_argument("Invalid base64 length");
	}

	const std::size_t firstPadding = data.find('=');
	if (firstPadding != std::string::npos)
	{
		if (firstPadding < data.size() - 2U)
		{
			throw std::invalid_argument("Invalid base64 padding");
		}
		if (firstPadding == data.size() - 2U && data.back() != '=')
		{
			throw std::invalid_argument("Invalid base64 padding");
		}
	}

	std::vector<std::uint8_t> output(3U * (data.size() / 4U));
	const int decodedLength = EVP_DecodeBlock(output.data(),
			reinterpret_cast<const unsigned char *>(data.data()), static_cast<int>(data.size()));
	if (decodedLength < 0)
	{
		throw std::invalid_argument("Invalid base64 data");
	}

	std::size_t outputLength = static_cast<std::size_t>(decodedLength);
	if (outputLength >= 1U && data[data.size() - 1U] == '=')
	{
		--outputLength;
	}
	if (outputLength >= 1U && data[data.size() - 2U] == '=')
	{
		--outputLength;
	}
	output.resize(outputLength);
	return output;
}

/*****************************************************************************/
std::vector<std::uint8_t> decodeSalt(const std::string &saltBase64)
{
	std::vector<std::uint8_t> salt;
	try
	{
		salt = base64Decode(saltBase64);
	}
	catch (const std::invalid_argument &)
	{
		throw std::invalid_argument("SCRAM salt is not valid base64");
	}
	if (salt.empty())
	{
		throw std::invalid_argument("SCRAM salt is empty");
	}
	return salt;
}

std::vector<std::uint8_t> decodeKey(const std::string &value, const char *name)
{
	std::vector<std::uint8_t> key = base64Decode(value);
	if (key.size() != KEY_SIZE)
	{
		throw std::invalid_argument(std::string("SCRAM ") + name
				+ " has invalid length");
	}
	return key;
}

std::string clientFinalWithoutProof(const std::string &combinedNonce)
{
	return std::string("c=") + CHANNEL_BINDING_BASE64 + ",r=" + combinedNonce;
}

std::string buildAuthMessage(const std::string &clientFirstBare,
		const std::string &serverFirst, const std::string &clientFinal)
{
	return clientFirstBare + "," + serverFirst + "," + clientFinal;
}

std::string saslPrepare(const std::string & input)
{
	if (input.empty())
	{
		return {};
	}

	const std::vector<UChar> source = utf8ToUtf16(input);
	if (source.empty())
	{
		return {};
	}

	UErrorCode error = U_ZERO_ERROR;
	std::unique_ptr<UStringPrepProfile, UStringPrepProfileDeleter> profile(
			usprep_openByType(USPREP_RFC4013_SASLPREP, &error));
	if (U_FAILURE(error) || profile == nullptr)
	{
		throw std::runtime_error("Could not initialize SASLprep");
	}

	error = U_ZERO_ERROR;
	const std::int32_t required = usprep_prepare(profile.get(), source.data(),
			static_cast<std::int32_t>(source.size()), nullptr, 0, USPREP_DEFAULT,
			nullptr, &error);
	if (error != U_BUFFER_OVERFLOW_ERROR && U_FAILURE(error))
	{
		throw std::invalid_argument("Input is rejected by SASLprep");
	}
	if (required <= 0)
	{
		return {};
	}

	error = U_ZERO_ERROR;
	std::vector<UChar> output(static_cast<std::size_t>(required));
	// The first call returned the required length; this call fills it.
	const std::int32_t actual = usprep_prepare(profile.get(), source.data(),
			static_cast<std::int32_t>(source.size()), output.data(), required,
			USPREP_DEFAULT, nullptr, &error);
	if (U_FAILURE(error))
	{
		throw std::invalid_argument("Input is rejected by SASLprep");
	}
	output.resize(static_cast<std::size_t>(actual));
	return utf16ToUtf8(output.data(), actual);
}

Verifier makeVerifier(const std::string & password, std::uint32_t iterations)
{
	validateIterations(iterations);
	std::vector<std::uint8_t> salt(SALT_SIZE);
	if (RAND_bytes(salt.data(), static_cast<int>(salt.size())) != 1)
	{
		throw std::runtime_error("Could not generate SCRAM salt");
	}
	return makeVerifierWithSalt(password, salt, iterations);
}

Verifier makeVerifierWithSalt(const std::string & password,
		const std::vector<std::uint8_t> & salt, std::uint32_t iterations)
{
	validateIterations(iterations);
	if (salt.empty())
	{
		throw std::invalid_argument("SCRAM salt is empty");
	}

	const std::string preparedPassword = saslPrepare(password);
	const DerivedKeys keys = deriveVerifierKeys(preparedPassword, salt, iterations);

	Verifier verifier;
	verifier.salt = base64Encode(salt.data(), salt.size());
	verifier.iterations = iterations;
	verifier.storedKey = base64Encode(keys.storedKey.data(), keys.storedKey.size());
	verifier.serverKey = base64Encode(keys.serverKey.data(), keys.serverKey.size());
	return verifier;
}

std::string generateNonce()
{
	std::array<std::uint8_t, 18> random {};
	if (RAND_bytes(random.data(), static_cast<int>(random.size())) != 1)
	{
		throw std::runtime_error("Could not generate SCRAM nonce");
	}
	return base64Encode(random.data(), random.size());
}

ClientSession::~ClientSession()
{
	if (password_.empty() == false)
	{
		OPENSSL_cleanse(password_.data(), password_.size());
	}
	OPENSSL_cleanse(expectedServerSignature_.data(), expectedServerSignature_.size());
}

ClientSession::ClientSession(const std::string & user,
		const std::string & password, const std::string & clientNonce)
		: user_(saslPrepare(user)), password_(saslPrepare(password)),
		  clientNonce_(clientNonce.empty() ? generateNonce() : clientNonce)
{
	if (user_.empty())
	{
		throw std::invalid_argument("SCRAM username is empty");
	}
	validateNoncePart(clientNonce_, "client nonce");
	clientFirstBare_ = "n=" + escapeName(user_) + ",r=" + clientNonce_;
}

const std::string & ClientSession::user() const
{
	return user_;
}

const std::string & ClientSession::clientNonce() const
{
	return clientNonce_;
}

const std::string & ClientSession::clientFirstBare() const
{
	return clientFirstBare_;
}

std::string ClientSession::clientFinalProof(const std::string & combinedNonce,
		const std::string & saltBase64, std::uint32_t iterations)
{
	validateNoncePart(combinedNonce, "combined nonce");
	if (combinedNonce.size() <= clientNonce_.size()
			|| combinedNonce.compare(0U, clientNonce_.size(), clientNonce_) != 0)
	{
		throw std::invalid_argument("SCRAM combined nonce does not extend client nonce");
	}
	validateIterations(iterations);

	const std::vector<std::uint8_t> salt = decodeSalt(saltBase64);

	serverFirst_ = "r=" + combinedNonce + ",s=" + saltBase64
			+ ",i=" + std::to_string(iterations);
	clientFinalWithoutProof_ = clientFinalWithoutProof(combinedNonce);
	authMessage_ = buildAuthMessage(clientFirstBare_, serverFirst_,
			clientFinalWithoutProof_);

	const DerivedKeys keys = deriveVerifierKeys(password_, salt, iterations);
	ByteArray32 clientSignature = hmacSha256(keys.storedKey, authMessage_);
	expectedServerSignature_ = hmacSha256(keys.serverKey, authMessage_);
	expectedServerSignatureValid_ = true;

	std::array<std::uint8_t, KEY_SIZE> clientProof {};
	for (std::size_t i = 0; i < KEY_SIZE; ++i)
	{
		clientProof[i] = keys.clientKey[i] ^ clientSignature[i];
	}

	OPENSSL_cleanse(clientSignature.data(), clientSignature.size());
	const std::string proofBase64 = base64Encode(clientProof.data(), clientProof.size());
	OPENSSL_cleanse(clientProof.data(), clientProof.size());
	return proofBase64;
}

bool ClientSession::verifyServerFinal(const std::string & serverSignatureBase64) const
{
	if (expectedServerSignatureValid_ == false)
	{
		return false;
	}

	try
	{
		const std::vector<std::uint8_t> serverSignature =
				decodeKey(serverSignatureBase64, "server signature");
		return constantTimeEqual(serverSignature,
				std::vector<std::uint8_t>(expectedServerSignature_.begin(),
						expectedServerSignature_.end()));
	}
	catch (const std::invalid_argument &)
	{
		return false;
	}
}

ServerSession::~ServerSession()
{
	OPENSSL_cleanse(storedKey_.data(), storedKey_.size());
	OPENSSL_cleanse(serverKey_.data(), serverKey_.size());
	OPENSSL_cleanse(serverSignature_.data(), serverSignature_.size());
}

ServerSession::ServerSession(const std::string & user,
		const std::string & clientNonce, const Verifier & verifier,
		const std::string & serverNonce)
		: user_(saslPrepare(user)), saltBase64_(verifier.salt),
		  iterations_(verifier.iterations)
{
	if (user_.empty())
	{
		throw std::invalid_argument("SCRAM username is empty");
	}
	validateNoncePart(clientNonce, "client nonce");
	validateIterations(iterations_);

	const std::string serverNoncePart = serverNonce.empty() ? generateNonce() : serverNonce;
	validateNoncePart(serverNoncePart, "server nonce");
	combinedNonce_ = clientNonce + serverNoncePart;
	clientFirstBare_ = "n=" + escapeName(user_) + ",r=" + clientNonce;
	serverFirst_ = "r=" + combinedNonce_ + ",s=" + saltBase64_
			+ ",i=" + std::to_string(iterations_);

	decodeSalt(saltBase64_);

	const std::vector<std::uint8_t> storedKey =
			decodeKey(verifier.storedKey, "stored key");
	const std::vector<std::uint8_t> serverKey =
			decodeKey(verifier.serverKey, "server key");
	std::copy(storedKey.begin(), storedKey.end(), storedKey_.begin());
	std::copy(serverKey.begin(), serverKey.end(), serverKey_.begin());
}

const std::string & ServerSession::user() const
{
	return user_;
}

const std::string & ServerSession::combinedNonce() const
{
	return combinedNonce_;
}

const std::string & ServerSession::saltBase64() const
{
	return saltBase64_;
}

std::uint32_t ServerSession::iterations() const
{
	return iterations_;
}

const std::string & ServerSession::serverFirstMessage() const
{
	return serverFirst_;
}

bool ServerSession::verifyClientFinal(const std::string & combinedNonce,
		const std::string & clientProofBase64)
{
	verified_ = false;
	if (combinedNonce != combinedNonce_)
	{
		return false;
	}

	std::vector<std::uint8_t> clientProof;
	try
	{
		clientProof = decodeKey(clientProofBase64, "client proof");
	}
	catch (const std::invalid_argument &)
	{
		return false;
	}

	const std::string finalWithoutProof = clientFinalWithoutProof(combinedNonce_);
	const std::string authMessage = buildAuthMessage(clientFirstBare_, serverFirst_,
			finalWithoutProof);
	const ByteArray32 clientSignature = hmacSha256(storedKey_, authMessage);

	std::array<std::uint8_t, KEY_SIZE> recoveredClientKey {};
	for (std::size_t i = 0; i < KEY_SIZE; ++i)
	{
		recoveredClientKey[i] = clientProof[i] ^ clientSignature[i];
	}
	const ByteArray32 recoveredStoredKey = sha256(recoveredClientKey.data(),
			recoveredClientKey.size());
	if (constantTimeEqual(recoveredStoredKey, storedKey_) == false)
	{
		OPENSSL_cleanse(recoveredClientKey.data(), recoveredClientKey.size());
		return false;
	}

	serverSignature_ = hmacSha256(serverKey_, authMessage);
	verified_ = true;
	OPENSSL_cleanse(recoveredClientKey.data(), recoveredClientKey.size());
	return true;
}

std::string ServerSession::serverSignatureBase64() const
{
	if (verified_ == false)
	{
		return {};
	}
	return base64Encode(serverSignature_.data(), serverSignature_.size());
}

} // namespace scram
