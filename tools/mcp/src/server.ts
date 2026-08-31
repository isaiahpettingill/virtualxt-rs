import { execFileSync } from "node:child_process";
import * as net from "node:net";

import { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import { z } from "zod";

const DEFAULT_PORT = 12088;
const DEFAULT_HOST = "127.0.0.1";
const CONNECT_TIMEOUT_MS = 3000;
const RESPONSE_TIMEOUT_MS = 5000;

function isDisconnectedError(message: string): boolean {
  // Only true "not listening" errors should map to debug_server_unavailable.
  // Connect-timeout / response-timeout mean the TCP socket DID accept but the
  // core's retro_run loop is paused or stuck; reporting those as "not running"
  // misled callers into thinking the server was down.
  return message.startsWith("TCP error: connect ECONNREFUSED")
    || message.startsWith("TCP error: read ECONNRESET")
    || message.startsWith("TCP error: write EPIPE")
    || message.startsWith("TCP error: socket hang up")
    || message === "Connection closed before response received";
}

function isStuckError(message: string): boolean {
  return message.startsWith("Connect timeout after")
    || message.startsWith("Response timeout after");
}

function stuckResult(host: string, port: number, command: string, detail: string) {
  return toolResult({
    ok: false,
    connected: true,
    error: "debug_server_unresponsive",
    command,
    host,
    port,
    detail,
    message: `VirtualXT debug server on ${host}:${port} accepted the connection but did not respond. The libretro core's retro_run loop is likely paused (RetroArch paused, no content loaded, or the CPU is stuck). Resume RetroArch or load content, then retry.`,
  });
}

/** Process C-style escape sequences (\n, \t, \b, \\) in a string so that
 *  JSON.stringify will produce the correct wire encoding for the debug server. */
function unescapeText(text: string): string {
  let result = "";
  for (let i = 0; i < text.length; i++) {
    if (text[i] === "\\" && i + 1 < text.length) {
      const next = text[i + 1];
      if (next === "n") { result += "\n"; i++; }
      else if (next === "t") { result += "\t"; i++; }
      else if (next === "b") { result += "\b"; i++; }
      else if (next === "\\") { result += "\\"; i++; }
      else { result += text[i]; }
    } else {
      result += text[i];
    }
  }
  return result;
}

async function sendCommand(
  cmd: Record<string, unknown>,
  host: string,
  port: number,
): Promise<Record<string, unknown>> {
  return await new Promise((resolve, reject) => {
    const socket = new net.Socket();
    let buf = "";
    let settled = false;

    const timeout = setTimeout(() => {
      if (!settled) {
        settled = true;
        socket.destroy();
        reject(new Error(`Response timeout after ${RESPONSE_TIMEOUT_MS}ms`));
      }
    }, RESPONSE_TIMEOUT_MS);

    socket.setTimeout(CONNECT_TIMEOUT_MS);

    socket.on("timeout", () => {
      if (!settled) {
        settled = true;
        clearTimeout(timeout);
        socket.destroy();
        reject(new Error(`Connect timeout after ${CONNECT_TIMEOUT_MS}ms`));
      }
    });

    socket.on("error", (err) => {
      if (!settled) {
        settled = true;
        clearTimeout(timeout);
        reject(new Error(`TCP error: ${err.message}`));
      }
    });

    socket.on("data", (chunk) => {
      buf += chunk.toString();
      const nl = buf.indexOf("\n");
      if (nl >= 0) {
        settled = true;
        clearTimeout(timeout);
        socket.destroy();
        try {
          resolve(JSON.parse(buf.slice(0, nl)) as Record<string, unknown>);
        } catch {
          reject(new Error(`Invalid JSON response: ${buf.slice(0, nl)}`));
        }
      }
    });

    socket.on("close", () => {
      if (!settled) {
        settled = true;
        clearTimeout(timeout);
        reject(new Error("Connection closed before response received"));
      }
    });

    socket.connect(port, host, () => {
      socket.write(JSON.stringify(cmd) + "\n");
    });
  });
}

function toolResult(resp: Record<string, unknown>) {
  return { content: [{ type: "text" as const, text: JSON.stringify(resp, null, 2) }] };
}

function disconnectedResult(host: string, port: number, command: string) {
  return toolResult({
    ok: false,
    connected: false,
    error: "debug_server_unavailable",
    command,
    host,
    port,
    message: `VirtualXT debug server is not running on ${host}:${port}. Start the develop core to attach.`,
  });
}

function toolError(message: string) {
  return { content: [{ type: "text" as const, text: message }], isError: true as const };
}

function parsePort(): number {
  const idx = process.argv.indexOf("--port");
  if (idx >= 0 && idx + 1 < process.argv.length) {
    const port = parseInt(process.argv[idx + 1] ?? "", 10);
    if (!Number.isNaN(port)) {
      return port;
    }
  }
  return DEFAULT_PORT;
}

function registerCommandTool(
  server: McpServer,
  name: string,
  description: string,
  schema: Record<string, z.ZodTypeAny>,
  buildCommand: (args: Record<string, unknown>) => Record<string, unknown>,
  host: string,
  port: number,
): void {
  server.tool(name, description, schema, async (args) => {
    try {
      const response = await sendCommand(buildCommand(args), host, port);
      return toolResult(response);
    } catch (error) {
      const message = (error as Error).message;
      if (isDisconnectedError(message)) {
        return disconnectedResult(host, port, name);
      }
      if (isStuckError(message)) {
        return stuckResult(host, port, name, message);
      }
      return toolError(`${name} failed: ${message}`);
    }
  });
}

async function main(): Promise<void> {
  const port = parsePort();
  const host = DEFAULT_HOST;

  const server = new McpServer({ name: "virtualxt", version: "0.1.0" });

  registerCommandTool(server, "vxt_status", "Get current CPU status.", {}, () => ({ cmd: "status" }), host, port);
  registerCommandTool(server, "vxt_step", "Step one or more instructions.", {
    count: z.number().int().min(1).max(1024).optional().describe("Instruction count"),
  }, (args) => ({ cmd: "step", count: args.count ?? 1 }), host, port);
  registerCommandTool(server, "vxt_continue", "Resume execution until stopped.", {}, () => ({ cmd: "continue" }), host, port);
  registerCommandTool(server, "vxt_stop", "Stop execution.", {}, () => ({ cmd: "stop" }), host, port);
  registerCommandTool(server, "vxt_reg_read", "Read a 16-bit CPU register.", {
    reg: z.string().describe("Register name: ax bx cx dx sp bp si di cs ss ds es ip flags"),
  }, (args) => ({ cmd: "reg_read", reg: args.reg }), host, port);
  registerCommandTool(server, "vxt_reg_write", "Write a 16-bit CPU register.", {
    reg: z.string().describe("Register name"),
    value: z.number().int().min(0).max(0xffff).describe("Register value"),
  }, (args) => ({ cmd: "reg_write", reg: args.reg, value: args.value }), host, port);
  registerCommandTool(server, "vxt_mem_read", "Read memory as a hex string.", {
    addr: z.number().int().nonnegative().describe("20-bit physical address"),
    length: z.number().int().min(1).max(256).describe("Bytes to read"),
  }, (args) => ({ cmd: "mem_read", addr: args.addr, length: args.length }), host, port);
  registerCommandTool(server, "vxt_mem_write", "Write memory from a hex string.", {
    addr: z.number().int().nonnegative().describe("20-bit physical address"),
    data: z.string().describe("Even-length hex string"),
  }, (args) => ({ cmd: "mem_write", addr: args.addr, data: args.data }), host, port);
  registerCommandTool(server, "vxt_bp_set", "Set a breakpoint at a linear address.", {
    addr: z.number().int().nonnegative().describe("20-bit linear address"),
  }, (args) => ({ cmd: "bp_set", addr: args.addr }), host, port);
  registerCommandTool(server, "vxt_bp_clear", "Clear a breakpoint by index.", {
    index: z.number().int().min(0).describe("Breakpoint index"),
  }, (args) => ({ cmd: "bp_clear", index: args.index }), host, port);
  registerCommandTool(server, "vxt_bp_list", "List active breakpoints.", {}, () => ({ cmd: "bp_list" }), host, port);
  registerCommandTool(server, "vxt_watch_set", "Set a watchpoint.", {
    addr: z.number().int().nonnegative(),
    length: z.number().int().min(1).max(65535).optional(),
    access: z.enum(["read", "write", "both"]).optional(),
  }, (args) => ({ cmd: "watch_set", addr: args.addr, length: args.length, access: args.access ?? "both" }), host, port);
  registerCommandTool(server, "vxt_watch_clear", "Clear a watchpoint by index.", {
    index: z.number().int().min(0),
  }, (args) => ({ cmd: "watch_clear", index: args.index }), host, port);
  registerCommandTool(server, "vxt_watch_list", "List active watchpoints.", {}, () => ({ cmd: "watch_list" }), host, port);
  registerCommandTool(server, "vxt_evt_watch_set", "Set an event watch for interrupt, segment, or I/O port.", {
    type: z.enum(["interrupt", "segment", "io"]),
    value: z.number().int().min(0).max(0xffff),
  }, (args) => ({ cmd: "evt_watch_set", type: args.type, value: args.value }), host, port);
  registerCommandTool(server, "vxt_evt_watch_clear", "Clear an event watch by index.", {
    index: z.number().int().min(0),
  }, (args) => ({ cmd: "evt_watch_clear", index: args.index }), host, port);
  registerCommandTool(server, "vxt_evt_watch_list", "List active event watches.", {}, () => ({ cmd: "evt_watch_list" }), host, port);
  registerCommandTool(server, "vxt_trace_dump", "Dump recent instruction trace entries.", {
    count: z.number().int().min(1).max(64).optional(),
  }, (args) => ({ cmd: "trace_dump", count: args.count ?? 16 }), host, port);
  registerCommandTool(server, "vxt_cga_regs", "Read current CGA registers.", {}, () => ({ cmd: "cga_regs" }), host, port);
  registerCommandTool(server, "vxt_cga_vram", "Read CGA VRAM as a hex string.", {
    offset: z.number().int().min(0).max(0xffff).optional(),
    length: z.number().int().min(1).max(512).optional(),
  }, (args) => ({ cmd: "cga_vram", offset: args.offset ?? 0, length: args.length ?? 128 }), host, port);

  registerCommandTool(server, "vxt_key", "Send a raw XT scan code set 1 byte to the keyboard controller. Bit 7 clear = key press (make), bit 7 set = key release (break). The CPU must be running (via vxt_continue) for the BIOS to process the scancode.", {
    scancode: z.number().int().min(0).max(255).describe("XT scan code set 1 byte (0-255). Make codes: 0x00-0x7F. Break codes: 0x80-0xFF."),
  }, (args) => ({ cmd: "key", scancode: args.scancode }), host, port);

  registerCommandTool(server, "vxt_key_tap", "Press and release a key. Accepts either a key name or a raw scancode. Runs CPU cycles between press and release so the BIOS can process the interrupt. The CPU does not need to be running first.", {
    key: z.string().optional().describe("Key name: esc, 0-9, a-z, f1-f10, enter, space, tab, backspace, ctrl, lshift, rshift, alt, capslock, up, down, left, right, home, end, pgup, pgdn, ins, del, etc."),
    scancode: z.number().int().min(0).max(127).optional().describe("XT scan code set 1 make code (0x00-0x7F). Alternative to key name."),
  }, (args) => {
    if (args.key) return { cmd: "key_tap", key: args.key };
    return { cmd: "key_tap", scancode: args.scancode };
  }, host, port);

  registerCommandTool(server, "vxt_key_string", "Type a string of ASCII characters. Each character is mapped to the correct XT scan codes with automatic shift handling for uppercase and symbols. Runs CPU cycles between each keypress. Supports JSON escape sequences: \\n (Enter), \\t (Tab), \\b (Backspace), \\\\ (backslash).", {
    text: z.string().describe("The text to type. Use \\n for Enter, \\t for Tab."),
  }, (args) => ({ cmd: "key_string", text: unescapeText(args.text as string) }), host, port);

  server.tool("vxt_screen", "Capture the current screen as a PNG image. Returns the rendered framebuffer as a base64-encoded PNG. Works with any video adapter.", {}, async () => {
    try {
      const response = await sendCommand({ cmd: "screen" }, host, port);
      if (!response.ok || typeof response.data !== "string") {
        return toolResult(response);
      }
      return {
        content: [
          { type: "image" as const, data: response.data as string, mimeType: "image/png" },
          { type: "text" as const, text: `Screen captured: ${response.width}x${response.height}` },
        ],
      };
    } catch (error) {
      const message = (error as Error).message;
      if (isDisconnectedError(message)) {
        return disconnectedResult(host, port, "vxt_screen");
      }
      if (isStuckError(message)) {
        return stuckResult(host, port, "vxt_screen", message);
      }
      return toolError(`vxt_screen failed: ${message}`);
    }
  });

  server.tool("vxt_disassemble", "Disassemble bytes from memory using ndisasm in 16-bit mode.", {
    addr: z.number().int().nonnegative().describe("Start address"),
    length: z.number().int().min(1).max(128).describe("Number of bytes to disassemble"),
  }, async ({ addr, length }) => {
    try {
      const response = await sendCommand({ cmd: "mem_read", addr, length }, host, port);
      const hex = String(response.data ?? "");
      if (hex.length === 0) {
        return toolError("No data returned from mem_read");
      }

      const bytes = Buffer.from(hex, "hex");
      const output = execFileSync("ndisasm", ["-b", "16", "-o", String(addr), "-"], {
        input: bytes,
        encoding: "utf8",
      });
      return { content: [{ type: "text" as const, text: output }] };
    } catch (error) {
      const message = (error as Error).message;
      if (isDisconnectedError(message)) {
        return disconnectedResult(host, port, "vxt_disassemble");
      }
      if (isStuckError(message)) {
        return stuckResult(host, port, "vxt_disassemble", message);
      }
      return toolError(`vxt_disassemble failed: ${message}`);
    }
  });

  server.tool("vxt_help", "List the available VirtualXT MCP tools.", {}, async () => {
    return {
      content: [{
        type: "text" as const,
        text: [
          "vxt_status",
          "vxt_step",
          "vxt_continue",
          "vxt_stop",
          "vxt_reg_read",
          "vxt_reg_write",
          "vxt_mem_read",
          "vxt_mem_write",
          "vxt_bp_set",
          "vxt_bp_clear",
          "vxt_bp_list",
          "vxt_watch_set",
          "vxt_watch_clear",
          "vxt_watch_list",
          "vxt_evt_watch_set",
          "vxt_evt_watch_clear",
          "vxt_evt_watch_list",
          "vxt_trace_dump",
          "vxt_cga_regs",
          "vxt_cga_vram",
          "vxt_key",
          "vxt_key_tap",
          "vxt_key_string",
          "vxt_screen",
          "vxt_disassemble",
        ].join("\n"),
      }],
    };
  });

  const transport = new StdioServerTransport();
  await server.connect(transport);
}

main().catch((error) => {
  process.stderr.write(`virtualxt-mcp failed: ${(error as Error).message}\n`);
  process.exit(1);
});
