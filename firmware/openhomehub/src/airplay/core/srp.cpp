#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "srp.h"
#include "crypto.h"
#include <string.h>
#include <mbedtls/bignum.h>

namespace ap {

// RFC 5054 Appendix A, 3072-bit group.
static const char* kN3072 =
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DD"
    "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F"
    "83655D23DCA3AD961C62F356208552BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
    "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA0510"
    "15728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7"
    "ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864D87602733EC86A64521F2B18177B200C"
    "BBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF";

namespace {
struct Mpi {
  mbedtls_mpi m;
  Mpi() { mbedtls_mpi_init(&m); }
  ~Mpi() { mbedtls_mpi_free(&m); }
  Mpi(const Mpi&) = delete;
  operator mbedtls_mpi*() { return &m; }
  operator const mbedtls_mpi*() const { return &m; }
};
struct State {
  Mpi N, g, v, b, B, S, A, RR;   // RR: Montgomery cache for N, filled by the first exp_mod
};
std::vector<uint8_t> bytes(const mbedtls_mpi* x) {   // BYTES(): big-endian, no leading zeros
  std::vector<uint8_t> o(mbedtls_mpi_size(x));
  if (!o.empty()) mbedtls_mpi_write_binary(x, o.data(), o.size());
  return o;
}
std::vector<uint8_t> pad(const mbedtls_mpi* x) {     // PAD(): left-padded to the length of N
  std::vector<uint8_t> o(SrpServer::kNLen);
  mbedtls_mpi_write_binary(x, o.data(), o.size());
  return o;
}
void hash_to_mpi(const uint8_t h[64], mbedtls_mpi* x) { mbedtls_mpi_read_binary(x, h, 64); }

bool load_group(Mpi& N, Mpi& g) {
  return mbedtls_mpi_read_string(N, 16, kN3072) == 0 && mbedtls_mpi_lset(g, 5) == 0;
}
// x = H(s || H(I ":" P))
void compute_x(const std::vector<uint8_t>& user, const char* pass, const uint8_t* salt, size_t saltLen, uint8_t x[64]) {
  uint8_t inner[64];
  { Sha512 h; h.update(user); h.update(":"); h.update(pass); h.final(inner); }
  Sha512 h; h.update(salt, saltLen); h.update(inner, 64); h.final(x);
}
// k = H(BYTES(N) || PAD(g))
void compute_k(Mpi& N, Mpi& g, uint8_t k[64]) {
  Sha512 h; h.update(bytes(N)); h.update(pad(g)); h.final(k);
}
// u = H(PAD(A) || PAD(B))
void compute_u(Mpi& A, Mpi& B, uint8_t u[64]) {
  Sha512 h; h.update(pad(A)); h.update(pad(B)); h.final(u);
}
// M1 = H((H(N) xor H(g)) || H(I) || s || BYTES(A) || BYTES(B) || K); M2 = H(BYTES(A) || M1 || K)
void compute_proofs(Mpi& N, Mpi& g, const std::vector<uint8_t>& user, const std::vector<uint8_t>& salt, Mpi& A, Mpi& B,
                    const uint8_t K[64], uint8_t M1[64], uint8_t M2[64]) {
  uint8_t hn[64], hg[64], hi[64];
  sha512(bytes(N).data(), bytes(N).size(), hn);
  std::vector<uint8_t> gb = bytes(g);   // one byte 05: g is NOT padded here (SPEC 3.3)
  sha512(gb.data(), gb.size(), hg);
  for (int i = 0; i < 64; i++) hn[i] ^= hg[i];
  sha512(user.data(), user.size(), hi);
  { Sha512 h; h.update(hn, 64); h.update(hi, 64); h.update(salt); h.update(bytes(A)); h.update(bytes(B)); h.update(K, 64); h.final(M1); }
  { Sha512 h; h.update(bytes(A)); h.update(M1, 64); h.update(K, 64); h.final(M2); }
}
}  // namespace

SrpServer::SrpServer() : st_(new State) {}
SrpServer::~SrpServer() { delete (State*)st_; }

bool SrpServer::begin(const char* user, const char* pass, const uint8_t* salt, size_t saltLen, const uint8_t* b, size_t bLen) {
  State& s = *(State*)st_;
  user_.assign(user, user + strlen(user));
  salt_.assign(salt, salt + saltLen);
  if (!load_group(s.N, s.g)) return false;
  compute_x(user_, pass, salt, saltLen, x_);
  compute_k(s.N, s.g, k_);
  Mpi x, k, kv, gb;
  hash_to_mpi(x_, x);
  hash_to_mpi(k_, k);
  if (mbedtls_mpi_exp_mod(s.v, s.g, x, s.N, s.RR)) return false;                 // v = g^x
  if (mbedtls_mpi_read_binary(s.b, b, bLen)) return false;
  if (mbedtls_mpi_exp_mod(gb, s.g, s.b, s.N, s.RR)) return false;                // g^b
  if (mbedtls_mpi_mul_mpi(kv, k, s.v) || mbedtls_mpi_add_mpi(kv, kv, gb) || mbedtls_mpi_mod_mpi(s.B, kv, s.N)) return false;
  B_ = pad(s.B);
  return true;
}

bool SrpServer::set_A(const uint8_t* A, size_t len) {
  State& s = *(State*)st_;
  if (len == 0 || len > kNLen) return false;
  if (mbedtls_mpi_read_binary(s.A, A, len)) return false;
  Mpi r;
  if (mbedtls_mpi_mod_mpi(r, s.A, s.N) || mbedtls_mpi_cmp_int(r, 0) == 0) return false;   // A mod N == 0: reject
  compute_u(s.A, s.B, u_);
  Mpi u, vu, t;
  hash_to_mpi(u_, u);
  if (mbedtls_mpi_exp_mod(vu, s.v, u, s.N, s.RR)) return false;                  // v^u
  if (mbedtls_mpi_mul_mpi(t, s.A, vu) || mbedtls_mpi_mod_mpi(t, t, s.N)) return false;   // A * v^u mod N
  if (mbedtls_mpi_exp_mod(s.S, t, s.b, s.N, s.RR)) return false;                 // (A v^u)^b
  std::vector<uint8_t> sb = bytes(s.S);
  sha512(sb.data(), sb.size(), K_);
  compute_proofs(s.N, s.g, user_, salt_, s.A, s.B, K_, M1_, M2_);
  return true;
}

bool SrpServer::verify_M1(const uint8_t* m1, size_t len) const {
  if (len != 64) return false;
  uint8_t d = 0;
  for (int i = 0; i < 64; i++) d |= m1[i] ^ M1_[i];
  return d == 0;
}
std::vector<uint8_t> SrpServer::v_padded() const { return pad(((State*)st_)->v); }
std::vector<uint8_t> SrpServer::S_bytes() const { return bytes(((State*)st_)->S); }

// ---------------- client (tests) ----------------
namespace {
struct ClientState { Mpi N, g, a, A, RR; };
}
SrpClient::SrpClient() : st_(new ClientState) {}
SrpClient::~SrpClient() { delete (ClientState*)st_; }

bool SrpClient::begin(const char* user, const char* pass, const uint8_t* a, size_t aLen) {
  ClientState& s = *(ClientState*)st_;
  user_.assign(user, user + strlen(user));
  pass_.assign(pass, pass + strlen(pass));
  if (!load_group(s.N, s.g) || mbedtls_mpi_read_binary(s.a, a, aLen)) return false;
  if (mbedtls_mpi_exp_mod(s.A, s.g, s.a, s.N, s.RR)) return false;
  A_ = pad(s.A);
  return true;
}

bool SrpClient::set_salt_B(const uint8_t* salt, size_t saltLen, const uint8_t* Bb, size_t BLen) {
  ClientState& s = *(ClientState*)st_;
  std::string pass(pass_.begin(), pass_.end());
  uint8_t xh[64], kh[64], uh[64];
  compute_x(user_, pass.c_str(), salt, saltLen, xh);
  compute_k(s.N, s.g, kh);
  Mpi B, x, k, u, gx, t, e, S;
  if (mbedtls_mpi_read_binary(B, Bb, BLen)) return false;
  compute_u(s.A, B, uh);
  hash_to_mpi(xh, x); hash_to_mpi(kh, k); hash_to_mpi(uh, u);
  // S = (B - k g^x)^(a + u x) mod N
  if (mbedtls_mpi_exp_mod(gx, s.g, x, s.N, s.RR)) return false;
  if (mbedtls_mpi_mul_mpi(t, k, gx) || mbedtls_mpi_mod_mpi(t, t, s.N)) return false;
  if (mbedtls_mpi_sub_mpi(t, B, t) || mbedtls_mpi_mod_mpi(t, t, s.N)) return false;
  if (mbedtls_mpi_mul_mpi(e, u, x) || mbedtls_mpi_add_mpi(e, e, s.a)) return false;
  if (mbedtls_mpi_exp_mod(S, t, e, s.N, s.RR)) return false;
  std::vector<uint8_t> sb = bytes(S);
  sha512(sb.data(), sb.size(), K_);
  std::vector<uint8_t> saltv(salt, salt + saltLen);
  compute_proofs(s.N, s.g, user_, saltv, s.A, B, K_, M1_, M2_);
  return true;
}

}  // namespace ap
#endif
