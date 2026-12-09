#include "noqeri/postgrest.h"
#include <cerrno>
#include <cstring>
#include <new>
#include <string>
#include <mutex>
#if defined(NOQERI_HAS_CURL)
#include <curl/curl.h>
struct nq_postgrest { std::string base, token; uint32_t timeout; size_t max_body; };
static size_t receive(char *data, size_t size, size_t count, void *opaque) {
  auto *body = static_cast<std::string *>(opaque);
  const size_t bytes = size * count;
  if (body->size() + bytes > 16 * 1024 * 1024) return 0;
  body->append(data, bytes); return bytes;
}
static void initialize_curl() { static std::once_flag once; std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); }); }
extern "C" {
nq_postgrest *nq_postgrest_create(const char *base, const char *token, uint32_t timeout, size_t max_body) {
  if (!base || std::strncmp(base, "https://", 8) != 0 || !token || !*token || !timeout || !max_body || max_body > 16 * 1024 * 1024) return nullptr;
  auto *client = new (std::nothrow) nq_postgrest{base, token, timeout, max_body}; return client;
}
int nq_postgrest_request(nq_postgrest *client, const char *method, const char *path,
                         const char *json_body, nq_postgrest_response *out) {
  if (!client || !method || !path || path[0] != '/' || !out ||
      (json_body && std::strlen(json_body) > client->max_body)) return -EINVAL;
  *out = {};
  initialize_curl();
  CURL *curl = curl_easy_init(); if (!curl) return -ENOMEM;
  std::string url = client->base + path, body;
  struct curl_slist *headers = nullptr;
  headers = curl_slist_append(headers, "Accept: application/json");
  headers = curl_slist_append(headers, "Content-Type: application/json");
  headers = curl_slist_append(headers, ("Authorization: Bearer " + client->token).c_str());
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str()); curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers); curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body); curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(client->timeout));
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(client->timeout));
  if (json_body) { curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body); curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(std::strlen(json_body))); }
  const CURLcode result = curl_easy_perform(curl); long status = 0; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_slist_free_all(headers); curl_easy_cleanup(curl);
  if (result != CURLE_OK) return -ETIMEDOUT;
  if (body.size() > client->max_body) return -EOVERFLOW;
  out->status = static_cast<int>(status); out->body_size = body.size();
  out->body = new (std::nothrow) char[body.size() + 1]; if (!out->body) return -ENOMEM;
  std::memcpy(const_cast<char *>(out->body), body.data(), body.size()); const_cast<char *>(out->body)[body.size()] = 0;
  return 0;
}
void nq_postgrest_response_free(nq_postgrest_response *response) { if (response) { delete[] response->body; *response = {}; } }
void nq_postgrest_destroy(nq_postgrest *client) { delete client; }
}
#else
struct nq_postgrest {};
extern "C" {
nq_postgrest *nq_postgrest_create(const char *, const char *, uint32_t, size_t) { return nullptr; }
int nq_postgrest_request(nq_postgrest *, const char *, const char *, const char *, nq_postgrest_response *) { return -ENOSYS; }
void nq_postgrest_response_free(nq_postgrest_response *response) { if (response) *response = {}; }
void nq_postgrest_destroy(nq_postgrest *) {}
}
#endif
