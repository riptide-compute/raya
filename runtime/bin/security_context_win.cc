// Copyright (c) 2017, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#if !defined(DART_IO_SECURE_SOCKET_DISABLED)

#include "platform/globals.h"
#if defined(DART_HOST_OS_WINDOWS)

#include "bin/security_context.h"

#include <openssl/bio.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <wincrypt.h>

#include "bin/directory.h"
#include "bin/file.h"
#include "bin/secure_socket_filter.h"
#include "bin/secure_socket_utils.h"
#include "platform/syslog.h"

#ifndef DART_TARGET_OS_WINDOWS_UWP
#pragma comment(lib, "crypt32.lib")
#endif

namespace dart {
namespace bin {

const intptr_t SSLCertContext::kApproximateSize = sizeof(SSLCertContext);

static void PrintSSLErr(const char* str) {
  int error = ERR_get_error();
  char error_string[SecureSocketUtils::SSL_ERROR_MESSAGE_BUFFER_SIZE];
  ERR_error_string_n(error, error_string,
                     SecureSocketUtils::SSL_ERROR_MESSAGE_BUFFER_SIZE);
  Syslog::PrintErr("%s %s\n", str, error_string);
}

#ifndef DART_TARGET_OS_WINDOWS_UWP
static bool AddCertificatesFromNamedSystemStore(const wchar_t* name,
                                                DWORD store_type,
                                                X509_STORE* store) {
  ASSERT(store_type == CERT_SYSTEM_STORE_CURRENT_USER ||
         store_type == CERT_SYSTEM_STORE_LOCAL_MACHINE);

  if (SSL_LOG_STATUS) {
    Syslog::Print("AddCertificatesFromNamedSystemStore %ls type: %s\n", name,
                  store_type == CERT_SYSTEM_STORE_CURRENT_USER
                      ? "Current User"
                      : "Local Machine");
  }

  HCERTSTORE cert_store =
      CertOpenStore(CERT_STORE_PROV_SYSTEM,
                    0,     // the encoding type is not needed
                    NULL,  // use the default HCRYPTPROV
                    store_type | CERT_STORE_READONLY_FLAG, name);

  if (cert_store == nullptr) {
    if (SSL_LOG_STATUS) {
      DWORD error = GetLastError();
      Syslog::PrintErr(
          "Failed to open Windows root store %ls type %d due to %d\n", name,
          store_type, error);
    }
    return false;
  }

  // Iterating through all certificates in the store. A nullptr is required to
  // start iteration.
  PCCERT_CONTEXT cert_context = nullptr;
  do {
    cert_context = CertEnumCertificatesInStore(cert_store, cert_context);
    if (cert_context == nullptr) {
      // reach the end of store.
      break;
    }
    BIO* root_cert_bio =
        BIO_new_mem_buf(const_cast<unsigned char*>(cert_context->pbCertEncoded),
                        cert_context->cbCertEncoded);
    // `root_cert` has to be initialized to nullptr, otherwise, it will be
    // considered as an existing X509 and cause segmentation fault.
    X509* root_cert = nullptr;
    if (d2i_X509_bio(root_cert_bio, &root_cert) == nullptr) {
      if (SSL_LOG_STATUS) {
        PrintSSLErr("Fail to read certificate");
      }
      BIO_free(root_cert_bio);
      continue;
    }
    BIO_free(root_cert_bio);

    if (SSL_LOG_STATUS) {
      auto s_name = X509_get_subject_name(root_cert);
      auto s_issuer_name = X509_get_issuer_name(root_cert);
      auto serial_number = X509_get_serialNumber(root_cert);
      BIGNUM* bn = ASN1_INTEGER_to_BN(serial_number, nullptr);
      char* hex = BN_bn2hex(bn);
      Syslog::Print("Considering root certificate serial: %s subject name: ",
                    hex);
      OPENSSL_free(hex);
      X509_NAME_print_ex_fp(stdout, s_name, 4, 0);
      Syslog::Print(" issuer:");
      X509_NAME_print_ex_fp(stdout, s_issuer_name, 4, 0);
      Syslog::Print("\n");
    }

    if (!SecureSocketUtils::IsCurrentTimeInsideCertValidDateRange(root_cert)) {
      if (SSL_LOG_STATUS) {
        Syslog::Print("...certificate is outside of its valid date range\n");
      }
      X509_free(root_cert);
      continue;
    }

    int status = X509_STORE_add_cert(store, root_cert);
    // Always free the certificate after use.
    X509_free(root_cert);
    if (status == 0) {
      int error = ERR_get_error();
      if (ERR_GET_REASON(error) == X509_R_CERT_ALREADY_IN_HASH_TABLE) {
        if (SSL_LOG_STATUS) {
          Syslog::Print("...duplicate\n");
        }
        continue;
      }
      if (SSL_LOG_STATUS) {
        PrintSSLErr("Failed to add certificate to x509 trust store");
      }
      CertFreeCertificateContext(cert_context);
      CertCloseStore(cert_store, 0);
      return false;
    }
  } while (cert_context != nullptr);

  // It always returns non-zero.
  CertFreeCertificateContext(cert_context);
  if (!CertCloseStore(cert_store, 0)) {
    if (SSL_LOG_STATUS) {
      PrintSSLErr("Fail to close system root store");
    }
    return false;
  }
  return true;
}

static bool AddCertificatesFromSystemStore(DWORD store_type,
                                           X509_STORE* store) {
  if (!AddCertificatesFromNamedSystemStore(L"ROOT", store_type, store)) {
    return false;
  }
  if (!AddCertificatesFromNamedSystemStore(L"CA", store_type, store)) {
    return false;
  }
  if (!AddCertificatesFromNamedSystemStore(L"TRUST", store_type, store)) {
    return false;
  }
  if (!AddCertificatesFromNamedSystemStore(L"MY", store_type, store)) {
    return false;
  }
  return true;
}
#endif  // ifdef DART_TARGET_OS_WINDOWS_UWP

// Add certificates from Windows trusted root store.
static bool AddCertificatesFromRootStore(X509_STORE* store) {
// The UWP platform doesn't support CertEnumCertificatesInStore hence
// this function cannot work when compiled in UWP mode.
#ifdef DART_TARGET_OS_WINDOWS_UWP
  return false;
#else
  if (!AddCertificatesFromSystemStore(CERT_SYSTEM_STORE_CURRENT_USER, store)) {
    return false;
  }

  if (!AddCertificatesFromSystemStore(CERT_SYSTEM_STORE_LOCAL_MACHINE, store)) {
    return false;
  }

  return true;
#endif  // ifdef DART_TARGET_OS_WINDOWS_UWP
}

void SSLCertContext::TrustBuiltinRoots() {
  // First, try to use locations specified on the command line.
  if (root_certs_file() != nullptr) {
    LoadRootCertFile(root_certs_file());
    return;
  }
  if (root_certs_cache() != nullptr) {
    LoadRootCertCache(root_certs_cache());
    return;
  }

  if (bypass_trusting_system_roots()) {
    if (SSL_LOG_STATUS) {
      Syslog::Print("Bypass trusting Windows built-in roots\n");
    }
  } else {
    if (SSL_LOG_STATUS) {
      Syslog::Print("Trusting Windows built-in roots\n");
    }
    X509_STORE* store = SSL_CTX_get_cert_store(context());
    if (AddCertificatesFromRootStore(store)) {
      // Windows' roots, including the ones it hasn't downloaded yet
      // (CertificateVerificationCallbackWin).
      set_trust_builtin(true);
      return;
    }
  }
  // Reset store. SSL_CTX_set_cert_store will take ownership of store. A manual
  // free is not needed.
  SSL_CTX_set_cert_store(context(), X509_STORE_new());
}

#ifndef DART_TARGET_OS_WINDOWS_UWP
// Raya: Windows doesn't keep every trusted root in its stores. A fresh
// Windows 11 has about 20 and downloads the others on demand (automatic root
// certificates update) the first time CryptoAPI builds a chain that needs one.
// BoringSSL only reads the stores, so on such a machine a site whose root
// hasn't been fetched yet (pub.dev: GlobalSign Root CA) failed with "unable to
// get local issuer certificate". When the chain can't be completed from the
// store, ask CryptoAPI to build it, which fetches the missing root; if Windows
// trusts the chain, its root joins this context's store and verification goes
// on (the host name, validity and the remaining checks still apply).
static bool IsMissingIssuerError(int error) {
  return error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT ||
         error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY ||
         error == X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE ||
         error == X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN;
}

static bool AddEncodedCertificate(HCERTSTORE store,
                                  X509* cert,
                                  PCCERT_CONTEXT* added) {
  unsigned char* der = nullptr;
  int length = i2d_X509(cert, &der);
  if (length <= 0) return false;
  BOOL ok = CertAddEncodedCertificateToStore(
      store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, der, length,
      CERT_STORE_ADD_ALWAYS, added);
  OPENSSL_free(der);
  return ok != 0;
}

// Builds the chain of `store_ctx`'s certificate with CryptoAPI (which may
// download a missing root) and, when Windows trusts it for server
// authentication, adds its root to `store_ctx`'s trust store.
static bool TrustRootFromWindows(X509_STORE_CTX* store_ctx) {
  X509* leaf = X509_STORE_CTX_get0_cert(store_ctx);
  if (leaf == nullptr) return false;
  HCERTSTORE memory = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0,
                                    CERT_STORE_CREATE_NEW_FLAG, nullptr);
  if (memory == nullptr) return false;
  bool trusted = false;
  PCCERT_CONTEXT leaf_context = nullptr;
  PCCERT_CHAIN_CONTEXT chain = nullptr;
  if (AddEncodedCertificate(memory, leaf, &leaf_context)) {
    STACK_OF(X509)* untrusted = X509_STORE_CTX_get0_untrusted(store_ctx);
    for (size_t i = 0; untrusted != nullptr && i < sk_X509_num(untrusted);
         i++) {
      AddEncodedCertificate(memory, sk_X509_value(untrusted, i), nullptr);
    }
    char server_auth[] = szOID_PKIX_KP_SERVER_AUTH;
    LPSTR usages[] = {server_auth};
    CERT_CHAIN_PARA para = {};
    para.cbSize = sizeof(para);
    para.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
    para.RequestedUsage.Usage.cUsageIdentifier = 1;
    para.RequestedUsage.Usage.rgpszUsageIdentifier = usages;
    // No CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL: retrieval is what fetches a
    // root Windows doesn't have yet.
    if (CertGetCertificateChain(nullptr, leaf_context, nullptr, memory, &para,
                                0, nullptr, &chain) &&
        chain->cChain > 0) {
      CERT_CHAIN_POLICY_PARA policy_para = {};
      policy_para.cbSize = sizeof(policy_para);
      CERT_CHAIN_POLICY_STATUS policy_status = {};
      policy_status.cbSize = sizeof(policy_status);
      // The SSL policy without a server name: BoringSSL checks the name.
      if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain,
                                           &policy_para, &policy_status) &&
          policy_status.dwError == 0) {
        PCERT_SIMPLE_CHAIN simple = chain->rgpChain[0];
        PCCERT_CONTEXT root =
            simple->rgpElement[simple->cElement - 1]->pCertContext;
        const unsigned char* der = root->pbCertEncoded;
        X509* root_cert = d2i_X509(nullptr, &der, root->cbCertEncoded);
        if (root_cert != nullptr) {
          X509_STORE* store = X509_STORE_CTX_get0_store(store_ctx);
          trusted = X509_STORE_add_cert(store, root_cert) != 0 ||
                    ERR_GET_REASON(ERR_peek_last_error()) ==
                        X509_R_CERT_ALREADY_IN_HASH_TABLE;
          ERR_clear_error();
          X509_free(root_cert);
          if (SSL_LOG_STATUS) {
            Syslog::Print("Trusted a root Windows fetched for the chain\n");
          }
        }
      } else if (SSL_LOG_STATUS) {
        Syslog::Print("Windows doesn't trust the chain either: 0x%lx\n",
                      policy_status.dwError);
      }
    }
  }
  if (chain != nullptr) CertFreeCertificateChain(chain);
  if (leaf_context != nullptr) CertFreeCertificateContext(leaf_context);
  CertCloseStore(memory, 0);
  return trusted;
}

// Whether the connection's SecurityContext trusts the Windows roots: a context
// made with withTrustedRoots: false, or one using a root file or cache, must
// not have Windows complete its chains.
static bool ContextTrustsWindowsRoots(X509_STORE_CTX* store_ctx) {
  SSL* ssl = static_cast<SSL*>(
      X509_STORE_CTX_get_ex_data(store_ctx, SSL_get_ex_data_X509_STORE_CTX_idx()));
  if (ssl == nullptr) return false;
  SSLCertContext* context = static_cast<SSLCertContext*>(
      SSL_get_ex_data(ssl, SSLFilter::ssl_cert_context_index));
  return context != nullptr && context->trust_builtin();
}

static int CertificateVerificationCallbackWin(int preverify_ok,
                                              X509_STORE_CTX* store_ctx) {
  if (preverify_ok == 0 &&
      IsMissingIssuerError(X509_STORE_CTX_get_error(store_ctx)) &&
      ContextTrustsWindowsRoots(store_ctx) &&
      TrustRootFromWindows(store_ctx)) {
    X509_STORE_CTX_set_error(store_ctx, X509_V_OK);
    return 1;
  }
  return SSLCertContext::CertificateCallback(preverify_ok, store_ctx);
}
#endif  // ifndef DART_TARGET_OS_WINDOWS_UWP

void SSLCertContext::RegisterCallbacks(SSL* ssl) {
#ifndef DART_TARGET_OS_WINDOWS_UWP
  // A client verifies the server with BoringSSL and the Windows stores, and
  // lets CryptoAPI complete a chain whose root Windows hasn't downloaded yet
  // (a server's mode is set after this, in SSLFilter::Connect).
  SSL_set_verify(ssl, SSL_VERIFY_PEER, CertificateVerificationCallbackWin);
#endif
}

TrustEvaluateHandlerFunc SSLCertContext::GetTrustEvaluateHandler() {
  return nullptr;
}

}  // namespace bin
}  // namespace dart

#endif  // defined(DART_HOST_OS_WINDOWS)

#endif  // !defined(DART_IO_SECURE_SOCKET_DISABLED)
