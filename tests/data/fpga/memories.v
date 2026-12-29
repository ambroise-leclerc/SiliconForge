// The memories a synthesis infers: read at the clock or at once, written by one port or two, by bytes, with an initial
// content, an address range that does not start at zero. Every memory starts with a known content, so that the
// reference simulator and the engine start alike.
module memories(
    input  wire        clk,
    input  wire        rst,
    input  wire        we,
    input  wire        we2,
    input  wire        re,
    input  wire [1:0]  be,
    input  wire [3:0]  waddr,
    input  wire [3:0]  waddr2,
    input  wire [3:0]  raddr,
    input  wire [7:0]  wdata,
    output reg  [7:0]  read_first,
    output wire [7:0]  at_once,
    output reg  [7:0]  rom_q,
    output wire [7:0]  write_first,
    output reg  [15:0] by_bytes,
    output reg  [7:0]  enabled_reset,
    output reg  [7:0]  two_writers,
    output reg  [7:0]  offset_q,
    output wire [7:0]  rom_at_once,
    output reg  [7:0]  below_zero
);
    integer i;

    // Read at the clock: the read sees the word as it was before a write at the same edge.
    reg [7:0] ram1 [0:15];
    initial for (i = 0; i < 16; i = i + 1) ram1[i] = i * 3 + 1;
    always @(posedge clk) begin
        if (we) ram1[waddr] <= wdata;
        read_first <= ram1[raddr];
    end

    // Read at once, as distributed memory is.
    reg [7:0] ram2 [0:15];
    initial for (i = 0; i < 16; i = i + 1) ram2[i] = 8'hf0 - i;
    always @(posedge clk) if (we) ram2[waddr] <= wdata;
    assign at_once = ram2[raddr];

    // A table that is never written.
    reg [7:0] rom [0:15];
    initial for (i = 0; i < 16; i = i + 1) rom[i] = i * 17 + 3;
    always @(posedge clk) rom_q <= rom[raddr];
    assign rom_at_once = rom[waddr];

    // The address is registered, the data is not: a write at the address being read shows at once.
    reg [7:0] ram3 [0:15];
    reg [3:0] raddr_r = 4'd0;
    initial for (i = 0; i < 16; i = i + 1) ram3[i] = i ^ 8'h5a;
    always @(posedge clk) begin
        if (we) ram3[waddr] <= wdata;
        raddr_r <= raddr;
    end
    assign write_first = ram3[raddr_r];

    // Two bytes written apart.
    reg [15:0] ram4 [0:7];
    initial for (i = 0; i < 8; i = i + 1) ram4[i] = i * 16'h1111;
    always @(posedge clk) begin
        if (be[0]) ram4[waddr[2:0]][7:0] <= wdata;
        if (be[1]) ram4[waddr[2:0]][15:8] <= ~wdata;
        by_bytes <= ram4[raddr[2:0]];
    end

    // A read register with an enable and a reset.
    initial enabled_reset = 8'h00;
    always @(posedge clk)
        if (rst) enabled_reset <= 8'haa;
        else if (re) enabled_reset <= ram1[raddr];

    // Two writers: the second wins at the same address.
    reg [7:0] ram5 [0:15];
    initial for (i = 0; i < 16; i = i + 1) ram5[i] = 8'h80 + i;
    always @(posedge clk) begin
        if (we) ram5[waddr] <= wdata;
        if (we2) ram5[waddr2] <= ~wdata;
        two_writers <= ram5[raddr];
    end

    // Addresses 4 to 11.
    reg [7:0] ram6 [4:11];
    initial for (i = 4; i < 12; i = i + 1) ram6[i] = i + 8'h20;
    always @(posedge clk) begin
        if (we && waddr >= 4 && waddr < 12) ram6[waddr] <= wdata;
        if (raddr >= 4 && raddr < 12) offset_q <= ram6[raddr];
        else offset_q <= 8'h00;
    end

    // Addresses -4 to 3: the range crosses zero.
    reg [7:0] ram7 [-4:3];
    wire signed [3:0] signed_raddr = raddr[2:0] - 4'sd4, signed_waddr = waddr[2:0] - 4'sd4;
    initial for (i = -4; i < 4; i = i + 1) ram7[i] = 8'h40 + i;
    always @(posedge clk) begin
        if (we2) ram7[signed_waddr] <= wdata;
        below_zero <= ram7[signed_raddr];
    end
endmodule
