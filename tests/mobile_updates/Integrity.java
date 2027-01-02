package com.dishii.soh;

import java.io.IOException;
import java.security.MessageDigest;

public final class Integrity {
    private static void reject(long size, String digest, byte[] received) throws Exception {
        try {
            UpdateTransfer.verify(3, size, digest, received);
            throw new AssertionError("Accepted an invalid APK");
        } catch (IOException expected) {
            // A failed transfer must never reach the installer.
        }
    }

    public static void main(String[] args) throws Exception {
        String hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(new byte[] { 'a', 'b', 'c' });
        UpdateTransfer.verify(3, 3, hash, digest);
        reject(2, hash, digest);
        reject(4, hash, digest);
        reject(3, "", digest);
        reject(3, hash, new byte[31]);
        digest[31] ^= 1;
        reject(3, hash, digest);
    }
}
