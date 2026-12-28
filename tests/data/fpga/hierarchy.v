// Two instances of one module under a top: what the hierarchy of a netlist looks like before it is flattened.
module half_adder(input wire a, input wire b, output wire sum, output wire carry);
    assign sum = a ^ b;
    assign carry = a & b;
endmodule

module hierarchy(input wire [1:0] a, input wire [1:0] b, output wire [2:0] y, input wire through, output wire passed, output wire tied);
    wire c0, s1, c1, c2;
    half_adder low (.a(a[0]), .b(b[0]), .sum(y[0]), .carry(c0));
    half_adder high (.a(a[1]), .b(b[1]), .sum(s1), .carry(c1));
    half_adder carry (.a(s1), .b(c0), .sum(y[1]), .carry(c2));
    assign y[2] = c1 | c2;
    assign passed = through;
    assign tied = 1'b1;
endmodule
