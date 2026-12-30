// Sends the settings to the display over USB (Web Serial). See readUsb() in src/main.cpp.
const $ = (id) => document.getElementById(id);

function show(text, kind) {
  $("status").textContent = text;
  $("status").className = kind || "";
}

// Collects lines from the display. wait() resolves with the first line that
// matches, or null after the time is up.
class Lines {
  constructor(port) {
    this.reader = port.readable.getReader();
    this.waiting = null;
    this.done = this.run();
  }
  async run() {
    const decoder = new TextDecoder();
    let text = "";
    try {
      for (;;) {
        const { value, done } = await this.reader.read();
        if (done) break;
        text += decoder.decode(value, { stream: true });
        const lines = text.split("\n");
        text = lines.pop();
        for (const line of lines) if (this.waiting) this.waiting(line.trim());
      }
    } catch (e) { /* unplugged: the waits run out */ }
  }
  wait(match, ms) {
    return new Promise((resolve) => {
      const end = (line) => { clearTimeout(timer); this.waiting = null; resolve(line); };
      const timer = setTimeout(() => end(null), ms);
      this.waiting = (line) => { if (match.test(line)) end(line); };
    });
  }
}

async function sendSettings(port, settings) {
  await port.open({ baudRate: 115200 });
  let lines, writer;
  try {
    await port.setSignals({ dataTerminalReady: false, requestToSend: false });  // let it run
    lines = new Lines(port);
    writer = port.writable.getWriter();
    const send = (text) => writer.write(new TextEncoder().encode(text + "\n"));

    // Opening the port can restart the display, and a check-in can keep it busy.
    show("Looking for the freezer monitor...");
    let found = null;
    for (let i = 0; i < 40 && !found; i++) {
      const answer = lines.wait(/^FREEZER MONITOR$/, 1000);
      await send(i ? "HELLO" : "\nHELLO");
      found = await answer;
    }
    if (!found) throw new Error("No answer from the display. Flash the firmware first, then try again.");

    const answer = lines.wait(/^SETUP (SAVED|ERROR)/, 40000);
    await send(["SETUP", settings.ssid, settings.password, settings.url].join("\t"));
    const reply = await answer;
    if (!reply) throw new Error("The display did not confirm. Try again.");
    if (!reply.startsWith("SETUP SAVED")) throw new Error(reply.replace("SETUP ERROR: ", "Not saved: "));

    show("Saved. Waiting for the display to join your Wi-Fi...");
    const joined = await lines.wait(/^WIFI CONNECTED$/, 45000);
    if (!joined) {
      throw new Error("Saved, but the display has not joined the Wi-Fi. Check the name and password, and that the network is 2.4 GHz.");
    }
    show("Done. The display is on your Wi-Fi. Its screen shows the last check-in once the first one gets through.", "good");
  } finally {
    if (writer) writer.releaseLock();
    if (lines) {
      await lines.reader.cancel().catch(() => {});
      await lines.done;
      lines.reader.releaseLock();
    }
    await port.close().catch(() => {});
  }
}

$("show").addEventListener("change", () => { $("password").type = $("show").checked ? "text" : "password"; });

$("form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const settings = { ssid: $("ssid").value, password: $("password").value, url: $("url").value.trim() };
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (e) {
    show("No port chosen.", "bad");
    return;
  }
  $("send").disabled = true;
  try {
    await sendSettings(port, settings);
  } catch (e) {
    const busy = e.name === "InvalidStateError" || e.name === "NetworkError";
    show(busy ? "The port is busy or was unplugged. Close other programs that use it, then try again." : e.message, "bad");
  }
  $("send").disabled = false;
});

if (!("serial" in navigator)) {
  $("send").disabled = true;
  show("This browser can't talk to the display. Use Chrome or Edge on a computer.", "bad");
}
