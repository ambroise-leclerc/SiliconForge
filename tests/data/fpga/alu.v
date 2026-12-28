// A small arithmetic and logic unit with a registered result: mapped to gates and to lookup tables, it exercises the
// fine-grained cells of Yosys.
module alu(
    input  wire       clk,
    input  wire       rst_n,
    input  wire       en,
    input  wire [2:0] op,
    input  wire [3:0] a,
    input  wire [3:0] b,
    output reg  [3:0] y,
    output reg        carry,
    output reg  [3:0] result = 4'd0,
    output reg        flag = 1'b0,
    output reg  [3:0] total = 4'd0
);
    always @* begin
        carry = 1'b0;
        case (op)
            3'd0: {carry, y} = a + b;
            3'd1: {carry, y} = a - b;
            3'd2: y = a & b;
            3'd3: y = a | b;
            3'd4: y = a ^ b;
            3'd5: y = ~(a | b);
            3'd6: y = {3'b0, a < b};
            default: y = a[0] ? b : ~b;
        endcase
    end
    always @(posedge clk or negedge rst_n)
        if (!rst_n) result <= 4'd0;
        else if (en) result <= y;
    always @(posedge clk) flag <= carry;
    always @(posedge clk) if (!en) total <= 4'd0; else total <= total + y;
endmodule
