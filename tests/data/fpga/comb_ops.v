// The operators of Verilog, each on its own output: what Yosys turns into its word-level cells.
module comb_ops(
    input  wire        [7:0]  a,
    input  wire        [4:0]  b,
    input  wire signed [7:0]  sa,
    input  wire signed [4:0]  sb,
    input  wire        [3:0]  n,
    input  wire               s,
    output wire        [8:0]  add,
    output wire        [7:0]  sub,
    output wire        [12:0] mul,
    output wire        [7:0]  div,
    output wire        [4:0]  mod,
    output wire signed [8:0]  sadd,
    output wire signed [8:0]  ssub,
    output wire signed [12:0] smul,
    output wire signed [7:0]  sdiv,
    output wire signed [7:0]  smod,
    output wire        [8:0]  mixed,
    output wire        [7:0]  neg,
    output wire signed [11:0] sneg,
    output wire signed [11:0] sext,
    output wire        [11:0] zext,
    output wire        [7:0]  band,
    output wire        [7:0]  bor,
    output wire        [7:0]  bxor,
    output wire        [7:0]  bxnor,
    output wire        [7:0]  bnot,
    output wire signed [7:0]  sband,
    output wire        [15:0] shl,
    output wire        [7:0]  shr,
    output wire signed [7:0]  sshr,
    output wire signed [11:0] sshr_wide,
    output wire signed [7:0]  sshr_logical,
    output wire signed [11:0] sshl,
    output wire        [7:0]  shl_by_wide,
    output wire               lt, le, eq, ne, ge, gt,
    output wire               slt, sle, seq, sne, sge, sgt,
    output wire               mixed_lt,
    output wire               r_and, r_or, r_xor, r_xnor, l_not, l_and, l_or,
    output wire        [7:0]  mux,
    output reg         [7:0]  cased,
    output reg         [3:0]  priority_case,
    output wire               picked,
    output wire        [3:0]  part,
    output wire        [3:0]  signed_part,
    output wire        [12:0] joined,
    output wire        [15:0] repeated
);
    assign add          = a + b;
    assign sub          = a - b;
    assign mul          = a * b;
    assign div          = a / b;
    assign mod          = a % b;
    assign sadd         = sa + sb;
    assign ssub         = sa - sb;
    assign smul         = sa * sb;
    assign sdiv         = sa / sb;
    assign smod         = sa % sb;
    assign mixed        = sa + b;
    assign neg          = -a;
    assign sneg         = -sa;
    assign sext         = sa;
    assign zext         = a;
    assign band         = a & b;
    assign bor          = a | b;
    assign bxor         = a ^ b;
    assign bxnor        = a ~^ b;
    assign bnot         = ~a;
    assign sband        = sa & sb;
    assign shl          = a << n;
    assign shr          = a >> n;
    assign sshr         = sa >>> n;
    assign sshr_wide    = sa >>> n;
    assign sshr_logical = sa >> n;
    assign sshl         = sa <<< n;
    assign shl_by_wide  = a << sa;
    assign lt           = a < b;
    assign le           = a <= b;
    assign eq           = a == b;
    assign ne           = a != b;
    assign ge           = a >= b;
    assign gt           = a > b;
    assign slt          = sa < sb;
    assign sle          = sa <= sb;
    assign seq          = sa == sb;
    assign sne          = sa != sb;
    assign sge          = sa >= sb;
    assign sgt          = sa > sb;
    assign mixed_lt     = sa < b;
    assign r_and        = &b;
    assign r_or         = |a;
    assign r_xor        = ^a;
    assign r_xnor       = ~^a;
    assign l_not        = !a;
    assign l_and        = a && b;
    assign l_or         = a || b;
    assign mux          = s ? a : sa;
    assign picked       = a[n[2:0]];
    assign part         = a[n[1:0] +: 4];
    assign signed_part  = a[sb +: 4];
    assign joined       = {b, a};
    assign repeated     = {2{a}};
    always @* begin
        case (n)
            4'd0: cased = a;
            4'd1: cased = sa;
            4'd2: cased = {3'b0, b};
            4'd7: cased = 8'h5a;
            4'd9: cased = a ^ sa;
            default: cased = 8'hff;
        endcase
        casez (b)
            5'b1????: priority_case = 4'd4;
            5'b01???: priority_case = 4'd3;
            5'b001??: priority_case = 4'd2;
            5'b0001?: priority_case = 4'd1;
            default:  priority_case = 4'd0;
        endcase
    end
endmodule
