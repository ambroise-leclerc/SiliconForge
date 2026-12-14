#!/bin/sh
# Calls one tool of the MCP server of the window from the shell of its terminal, as a client does: a session opened by
# `initialize`, the call, the end of the session. Usage: sh mcp-call.sh <tool> <arguments as JSON>
post() {
    curl -s -X POST "$SILICONFORGE_MCP_URL" -H "Authorization: Bearer $SILICONFORGE_MCP_TOKEN" \
        -H 'Content-Type: application/json' -H 'Accept: application/json, text/event-stream' "$@"
}
initialize='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"spec","version":"1"}}}'
session=$(post -D - -o /dev/null -d "$initialize" | tr -d '\r' | sed -n 's/^[Mm][Cc][Pp]-[Ss]ession-[Ii][Dd]: *//p')
[ -n "$session" ] || exit 1
in_session() { post -H "Mcp-Session-Id: $session" -H 'MCP-Protocol-Version: 2025-11-25' "$@" > /dev/null; }
in_session -d '{"jsonrpc":"2.0","method":"notifications/initialized"}'
in_session -d "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"$1\",\"arguments\":$2}}"
curl -s -o /dev/null -X DELETE "$SILICONFORGE_MCP_URL" -H "Authorization: Bearer $SILICONFORGE_MCP_TOKEN" \
    -H "Mcp-Session-Id: $session" -H 'MCP-Protocol-Version: 2025-11-25'
