#include "firma.h"

#include "chiaveaggiornamenti.h"

#include <QCryptographicHash>

#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#else
#include <memory>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/rsa.h>
#endif

namespace mdr {

bool verificaFirma(const QByteArray& dati, const QByteArray& firma, const QByteArray& modulo, quint32 esponente)
{
#ifdef Q_OS_WIN
    if (modulo.isEmpty() || firma.size() != modulo.size())
        return false;

    // BCRYPT_RSAKEY_BLOB seguito da esponente e modulo, entrambi big-endian.
    QByteArray esp;
    for (quint32 e = esponente; e > 0; e >>= 8)
        esp.prepend(char(e & 0xff));
    BCRYPT_RSAKEY_BLOB testa{};
    testa.Magic = BCRYPT_RSAPUBLIC_MAGIC;
    testa.BitLength = ULONG(modulo.size() * 8);
    testa.cbPublicExp = ULONG(esp.size());
    testa.cbModulus = ULONG(modulo.size());
    QByteArray blob(reinterpret_cast<const char*>(&testa), sizeof(testa));
    blob += esp;
    blob += modulo;

    BCRYPT_ALG_HANDLE algoritmo = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algoritmo, BCRYPT_RSA_ALGORITHM, nullptr, 0)))
        return false;
    BCRYPT_KEY_HANDLE chiave = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptImportKeyPair(algoritmo, nullptr, BCRYPT_RSAPUBLIC_BLOB, &chiave,
                                                 reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), 0));
    if (ok) {
        QByteArray impronta = QCryptographicHash::hash(dati, QCryptographicHash::Sha256);
        QByteArray f = firma;
        BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
        ok = BCRYPT_SUCCESS(BCryptVerifySignature(chiave, &padding,
                                                  reinterpret_cast<PUCHAR>(impronta.data()), ULONG(impronta.size()),
                                                  reinterpret_cast<PUCHAR>(f.data()), ULONG(f.size()),
                                                  BCRYPT_PAD_PKCS1));
        BCryptDestroyKey(chiave);
    }
    BCryptCloseAlgorithmProvider(algoritmo, 0);
    return ok;
#else
    if (modulo.isEmpty() || firma.size() != modulo.size())
        return false;

    // Stesso controllo di Windows (RSA PKCS#1 v1.5 con SHA-256), con OpenSSL 3
    auto via = [](auto* p, auto libera) { return std::unique_ptr<std::remove_pointer_t<decltype(p)>, decltype(libera)>(p, libera); };
    const auto n = via(BN_bin2bn(reinterpret_cast<const unsigned char*>(modulo.constData()), int(modulo.size()), nullptr), &BN_free);
    const auto e = via(BN_new(), &BN_free);
    const auto parti = via(OSSL_PARAM_BLD_new(), &OSSL_PARAM_BLD_free);
    if (!n || !e || !parti || !BN_set_word(e.get(), esponente)
        || !OSSL_PARAM_BLD_push_BN(parti.get(), OSSL_PKEY_PARAM_RSA_N, n.get())
        || !OSSL_PARAM_BLD_push_BN(parti.get(), OSSL_PKEY_PARAM_RSA_E, e.get()))
        return false;
    const auto parametri = via(OSSL_PARAM_BLD_to_param(parti.get()), &OSSL_PARAM_free);
    const auto creazione = via(EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr), &EVP_PKEY_CTX_free);
    EVP_PKEY* letta = nullptr;
    if (!parametri || !creazione || EVP_PKEY_fromdata_init(creazione.get()) <= 0
        || EVP_PKEY_fromdata(creazione.get(), &letta, EVP_PKEY_PUBLIC_KEY, parametri.get()) <= 0)
        return false;
    const auto chiave = via(letta, &EVP_PKEY_free);
    const auto controllo = via(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    EVP_PKEY_CTX* opzioni = nullptr;   // è di controllo
    return controllo && EVP_DigestVerifyInit(controllo.get(), &opzioni, EVP_sha256(), nullptr, chiave.get()) > 0
        && EVP_PKEY_CTX_set_rsa_padding(opzioni, RSA_PKCS1_PADDING) > 0
        && EVP_DigestVerify(controllo.get(), reinterpret_cast<const unsigned char*>(firma.constData()), size_t(firma.size()),
                            reinterpret_cast<const unsigned char*>(dati.constData()), size_t(dati.size())) == 1;
#endif
}

bool verificaFirmaAggiornamento(const QByteArray& dati, const QByteArray& firma)
{
    return verificaFirma(dati, firma, QByteArray::fromHex(chiavePubblicaModulo), chiavePubblicaEsponente);
}

} // namespace mdr
