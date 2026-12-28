package com.android.org.bouncycastle.crypto.tls;

import java.io.IOException;

/**
 * @deprecated Migrate to the (D)TLS API in com.android.org.bouncycastle.tls (bctls jar).
 */
public interface TlsCloseable
{
    public void close() throws IOException;
}
