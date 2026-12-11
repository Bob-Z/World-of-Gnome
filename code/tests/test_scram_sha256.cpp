#include "client_server.h"
#include "DataManager.h"
#include "ScramSha256.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

class Context;

std::string base_directory;
int client_server = 0;

static DataManager dataManager;

DataManager & getDataManager()
{
	return dataManager;
}

void register_lua_functions(Context * /*context*/)
{
}

static int failures = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		std::cerr << "FAIL: " << __FILE__ << ":" << __LINE__ << " " << #cond << std::endl; \
		++failures; \
	} \
} while (0)

static void test_rfc7677_vector()
{
	const std::string clientNonce = "rOprNGfwEbeRWgbNEkqO";
	const std::string serverNonce = "%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0";
	const std::string combinedNonce = clientNonce + serverNonce;
	const std::string saltBase64 = "W22ZaJ0SNY7soEsUEjb6gQ==";
	const std::vector<std::uint8_t> salt = scram::base64Decode(saltBase64);

	const scram::Verifier verifier = scram::makeVerifierWithSalt("pencil", salt, 4096U);
	scram::ClientSession client("user", "pencil", clientNonce);
	scram::ServerSession server("user", clientNonce, verifier, serverNonce);

	CHECK(client.clientFirstBare() == "n=user,r=rOprNGfwEbeRWgbNEkqO");
	CHECK(server.serverFirstMessage() ==
			"r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
			"s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096");
	CHECK(server.saltBase64() == saltBase64);
	CHECK(server.iterations() == 4096U);
	CHECK(server.combinedNonce() == combinedNonce);

	const std::string proof = client.clientFinalProof(combinedNonce, saltBase64, 4096U);
	CHECK(proof == "dHzbZapWIk4jUhN+Ute9ytag9zjfMHgsqmmiz7AndVQ=");
	CHECK(server.verifyClientFinal(combinedNonce, proof) == true);
	CHECK(server.serverSignatureBase64() ==
			"6rriTRBi23WpRR/wtup+mMhUZUn/dB5nLTJRsjl95G4=");
	CHECK(client.verifyServerFinal(server.serverSignatureBase64()) == true);
}

static void test_rejects_wrong_password_and_tampering()
{
	const std::string clientNonce = "clientnonce";
	const std::string serverNonce = "servernonce";
	const scram::Verifier verifier = scram::makeVerifier("correct horse battery staple", 4096U);

	scram::ClientSession wrongClient("user", "wrong password", clientNonce);
	scram::ServerSession wrongServer("user", clientNonce, verifier, serverNonce);
	const std::string wrongProof = wrongClient.clientFinalProof(
			wrongServer.combinedNonce(), wrongServer.saltBase64(), wrongServer.iterations());
	CHECK(wrongServer.verifyClientFinal(wrongServer.combinedNonce(), wrongProof) == false);

	scram::ClientSession client("user", "correct horse battery staple", clientNonce);
	scram::ServerSession server("user", clientNonce, verifier, serverNonce);
	const std::string proof = client.clientFinalProof(server.combinedNonce(),
			server.saltBase64(), server.iterations());
	std::string tamperedProof = proof;
	tamperedProof[0] = tamperedProof[0] == 'A' ? 'B' : 'A';
	CHECK(server.verifyClientFinal(server.combinedNonce(), tamperedProof) == false);

	// A fresh server requires a valid proof before ServerSignature is available.
	scram::ServerSession second("user", clientNonce, verifier, serverNonce);
	scram::ClientSession secondClient("user", "correct horse battery staple", clientNonce);
	const std::string validProof = secondClient.clientFinalProof(second.combinedNonce(),
			second.saltBase64(), second.iterations());
	CHECK(second.verifyClientFinal(second.combinedNonce(), validProof) == true);
	const std::string signature = second.serverSignatureBase64();
	std::string tamperedSignature = signature;
	tamperedSignature[0] = tamperedSignature[0] == 'A' ? 'B' : 'A';
	CHECK(secondClient.verifyServerFinal(tamperedSignature) == false);
	CHECK(secondClient.verifyServerFinal(signature) == true);
}

static void test_verifier_does_not_contain_password_and_base64_round_trip()
{
	const std::string password = "not stored anywhere";
	const scram::Verifier verifier = scram::makeVerifier(password);
	CHECK(verifier.salt != password);
	CHECK(verifier.storedKey != password);
	CHECK(verifier.serverKey != password);
	CHECK(scram::base64Decode(verifier.salt).size() == scram::SALT_SIZE);
	CHECK(scram::base64Decode(verifier.storedKey).size() == scram::KEY_SIZE);
	CHECK(scram::base64Decode(verifier.serverKey).size() == scram::KEY_SIZE);
	CHECK(scram::base64Decode(scram::base64Encode("hello")) ==
			std::vector<std::uint8_t>({'h', 'e', 'l', 'l', 'o'}));

	const std::string original = "verifier fields do not retain the password";
	const std::string encoded = scram::base64Encode(original);
	const std::vector<std::uint8_t> decoded = scram::base64Decode(encoded);
	CHECK(std::string(decoded.begin(), decoded.end()) == original);
}

static void test_sasl_prepare_and_name_escaping()
{
	CHECK(scram::saslPrepare("user") == "user");
	CHECK(scram::saslPrepare("I\xC2\xADX") == "IX");
	CHECK(scram::saslPrepare("A\xC2\xA0" "B") == "A B");
	CHECK(scram::saslPrepare("\xEF\xBC\xA1") == "A"); // fullwidth A -> A

	const scram::Verifier verifier = scram::makeVerifier("pencil", 4096U);
	scram::ClientSession client("user=name,with=characters", "pencil", "nonce");
	(void)verifier;
	CHECK(client.clientFirstBare().find("n=user=3Dname=2Cwith=3Dcharacters,r=nonce")
			== 0U);
}

int main()
{
	test_rfc7677_vector();
	test_rejects_wrong_password_and_tampering();
	test_verifier_does_not_contain_password_and_base64_round_trip();
	test_sasl_prepare_and_name_escaping();

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return 1;
	}

	std::cout << "ok" << std::endl;
	return 0;
}
