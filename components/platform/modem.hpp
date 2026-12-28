// Cellular data link (PPP) over the modem's UART: SIM7670G/SIM7600 or SIM800C.
// The line is multiplexed (CMUX) so calls and texts are handled while data flows.
#pragma once

namespace modem
{
    using TextHandler = void (*)(const char *sender, const char *text);

    void onText(TextHandler handler); // called from poll() and connect()
    // power on and register, and with data bring up PPP; takes up to a few minutes
    bool connect(bool withData);
    bool registered(); // on the network, even if data did not start
    bool textsWork();  // the modem accepts commands, so calls and texts are seen
    void poll();       // reject calls, read texts; call every few seconds from the same task
    bool internetReachable(); // tests the mobile link itself; takes up to half a minute
    void shutdown();   // drop the link so that connect() can start again
}
