// The registers a synthesis infers: plain, enabled, reset both ways, on either edge, clocked by another register, and a
// latch. Every register has an initial value, so that the reference simulator starts from a known state too.
module registers(
    input  wire       clk,
    input  wire       rst,
    input  wire       rst_n,
    input  wire       en,
    input  wire [7:0] d,
    output reg  [7:0] plain = 8'h00,
    output reg  [7:0] enabled = 8'h11,
    output reg  [7:0] sync_reset = 8'h22,
    output reg  [7:0] sync_reset_enabled = 8'h33,
    output reg  [7:0] enable_over_reset = 8'h44,
    output reg  [7:0] async_reset = 8'h55,
    output reg  [7:0] async_reset_enabled = 8'h66,
    output reg  [7:0] falling = 8'h77,
    output reg  [3:0] ripple = 4'h0,
    output reg  [7:0] shifted = 8'h01,
    output reg  [7:0] latched = 8'h00,
    output reg  [2:0] state = 3'd0,
    output wire       swapped
);
    reg a = 1'b0, b = 1'b1;
    assign swapped = a;
    always @(posedge clk) plain <= d;
    always @(posedge clk) if (en) enabled <= d;
    always @(posedge clk) if (rst) sync_reset <= 8'ha5; else sync_reset <= d;
    always @(posedge clk) if (rst) sync_reset_enabled <= 8'h3c; else if (en) sync_reset_enabled <= d;
    always @(posedge clk) if (en) begin if (rst) enable_over_reset <= 8'hc3; else enable_over_reset <= d; end
    always @(posedge clk or negedge rst_n) if (!rst_n) async_reset <= 8'h0f; else async_reset <= d;
    always @(posedge clk or posedge rst) if (rst) async_reset_enabled <= 8'hf0; else if (en) async_reset_enabled <= d;
    always @(negedge clk) falling <= d;
    // A ripple counter: each bit is clocked by the one before.
    always @(posedge clk) ripple[0] <= ~ripple[0];
    always @(posedge ripple[0]) ripple[1] <= ~ripple[1];
    always @(posedge ripple[1]) ripple[2] <= ~ripple[2];
    always @(posedge ripple[2]) ripple[3] <= ~ripple[3];
    always @(posedge clk) shifted <= {shifted[6:0], shifted[7] ^ d[0]};
    // Two registers that swap: each takes what the other held before the edge.
    always @(posedge clk) begin a <= b; b <= a; end
    always @* if (en) latched = d;
    always @(posedge clk)
        if (rst) state <= 3'd0;
        else case (state)
            3'd0: if (en) state <= 3'd1;
            3'd1: state <= d[0] ? 3'd2 : 3'd3;
            3'd2: state <= 3'd4;
            3'd3: if (d[1]) state <= 3'd4;
            3'd4: state <= 3'd0;
            default: state <= 3'd0;
        endcase
endmodule
