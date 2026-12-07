package io.github.markxyang.goosediary.data

import android.util.Base64
import java.io.File
import java.security.MessageDigest
import java.security.SecureRandom
import javax.crypto.Cipher
import javax.crypto.Mac
import javax.crypto.SecretKeyFactory
import javax.crypto.spec.IvParameterSpec
import javax.crypto.spec.PBEKeySpec
import javax.crypto.spec.SecretKeySpec

/**
 * End-to-End Encryption (GDE1) — 100% wire-compatible with core/c_shims/diary_crypto.c:
 *   - KDF: PBKDF2-HMAC-SHA256(passphrase, "goosediary-e2ee-v1", 100000, 64 bytes)
 *          -> K_enc = dk[0..31], K_mac = dk[32..63]
 *   - Cipher: AES-256-CTR (16-byte random IV)
 *   - Auth: Encrypt-then-MAC HMAC-SHA256(K_mac, "GDE1" || iv || ciphertext)
 */
object E2eeCrypto {
    private val MAGIC = "GDE1".toByteArray(Charsets.US_ASCII)
    private val SALT = "goosediary-e2ee-v1".toByteArray(Charsets.US_ASCII)
    private const val ITERATIONS = 100_000
    private val rng = SecureRandom()

    private var cachedPass: String? = null
    private var cachedKeys: Pair<ByteArray, ByteArray>? = null

    @Synchronized
    private fun deriveKeys(passphrase: String): Pair<ByteArray, ByteArray> {
        if (cachedPass == passphrase && cachedKeys != null) {
            return cachedKeys!!
        }
        val spec = PBEKeySpec(passphrase.toCharArray(), SALT, ITERATIONS, 512)
        val skf = SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256")
        val dk = skf.generateSecret(spec).encoded
        val kEnc = dk.copyOfRange(0, 32)
        val kMac = dk.copyOfRange(32, 64)
        cachedPass = passphrase
        cachedKeys = kEnc to kMac
        return kEnc to kMac
    }

    private fun hmacSha256(key: ByteArray, data: ByteArray, length: Int = data.size): ByteArray {
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(key, "HmacSHA256"))
        mac.update(data, 0, length)
        return mac.doFinal()
    }

    fun encryptBytes(plain: ByteArray, passphrase: String): ByteArray {
        val (kEnc, kMac) = deriveKeys(passphrase)
        val iv = ByteArray(16).also { rng.nextBytes(it) }
        val cipher = Cipher.getInstance("AES/CTR/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(kEnc, "AES"), IvParameterSpec(iv))
        val ct = if (plain.isEmpty()) ByteArray(0) else cipher.doFinal(plain)

        val out = ByteArray(4 + 16 + ct.size + 32)
        System.arraycopy(MAGIC, 0, out, 0, 4)
        System.arraycopy(iv, 0, out, 4, 16)
        System.arraycopy(ct, 0, out, 20, ct.size)
        val tag = hmacSha256(kMac, out, 20 + ct.size)
        System.arraycopy(tag, 0, out, 20 + ct.size, 32)
        return out
    }

    fun decryptBytes(blob: ByteArray, passphrase: String): ByteArray? {
        if (blob.size < 52) return null
        for (i in 0 until 4) if (blob[i] != MAGIC[i]) return null
        val ctLen = blob.size - 52
        val (kEnc, kMac) = deriveKeys(passphrase)
        val expectedTag = hmacSha256(kMac, blob, 20 + ctLen)
        val actualTag = blob.copyOfRange(20 + ctLen, blob.size)
        if (!MessageDigest.isEqual(expectedTag, actualTag)) return null

        val iv = blob.copyOfRange(4, 20)
        if (ctLen == 0) return ByteArray(0)
        val cipher = Cipher.getInstance("AES/CTR/NoPadding")
        cipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(kEnc, "AES"), IvParameterSpec(iv))
        return cipher.doFinal(blob, 20, ctLen)
    }

    fun encryptText(plain: String, passphrase: String): String {
        val blob = encryptBytes(plain.toByteArray(Charsets.UTF_8), passphrase)
        return "GDE1:" + Base64.encodeToString(blob, Base64.NO_WRAP)
    }

    fun decryptText(encStr: String, passphrase: String): String? {
        if (!encStr.startsWith("GDE1:") || passphrase.isEmpty()) return null
        val blob = try {
            Base64.decode(encStr.substring(5), Base64.DEFAULT)
        } catch (_: Exception) {
            return null
        }
        val plain = decryptBytes(blob, passphrase) ?: return null
        return String(plain, Charsets.UTF_8)
    }

    fun isEncryptedFile(file: File): Boolean {
        if (!file.exists() || file.length() < 4) return false
        val hdr = ByteArray(4)
        file.inputStream().use { if (it.read(hdr) != 4) return false }
        return hdr.contentEquals(MAGIC)
    }

    fun hashPin(pin: String): String {
        val md = MessageDigest.getInstance("SHA-256")
        md.update("goosediary-pin-v1:".toByteArray(Charsets.UTF_8))
        md.update(pin.toByteArray(Charsets.UTF_8))
        return md.digest().joinToString("") { "%02x".format(it) }
    }
}
