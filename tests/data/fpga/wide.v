// Values wider than a machine word: 100 bits, where the engine works by pieces.
module wide(
    input  wire         clk,
    input  wire         s,
    input  wire [99:0]  a,
    input  wire [99:0]  b,
    input  wire signed [69:0] c,
    output wire [99:0]  band,
    output wire [99:0]  bxor,
    output wire [99:0]  bnot,
    output wire [99:0]  mux,
    output wire signed [99:0] extended,
    output wire [129:0] joined,
    output wire [79:0]  sliced,
    output wire         eq,
    output wire         ne,
    output wire         any,
    output wire         all,
    output wire         none,
    output wire         both,
    output reg  [99:0]  kept = 100'h123456789abcdef0123456789
);
    assign band     = a & b;
    assign bxor     = a ^ b;
    assign bnot     = ~a;
    assign mux      = s ? a : b;
    assign extended = c;
    assign joined   = {a[29:0], b};
    assign sliced   = a[89:10];
    assign eq       = a == b;
    assign ne       = a != b;
    assign any      = |a;
    assign all      = &a;
    assign none     = !a;
    assign both     = a && b;
    always @(posedge clk) if (s) kept <= a ^ kept;
endmodule
