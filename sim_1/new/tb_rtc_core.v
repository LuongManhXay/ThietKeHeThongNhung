`timescale 1ns / 1ps

module tb_rtc_core;
    reg clk = 0;
    always #5 clk = ~clk; 

    reg         rst_n = 0;
    reg         en = 0;
    reg         irq_en = 0;
    reg         load_pulse = 0;
    reg         irq_clr_pulse = 0;
    reg  [31:0] divisor = 32'd4; 

    reg  [5:0]  set_sec = 0, set_min = 0;
    reg  [4:0]  set_hour = 0, set_day = 1;
    reg  [3:0]  set_month = 1;
    reg  [11:0] set_year = 2026;

    wire [5:0]  cur_sec, cur_min;
    wire [4:0]  cur_hour, cur_day;
    wire [3:0]  cur_month;
    wire [11:0] cur_year;
    wire [31:0] subsec_cnt;
    wire        irq_pending, irq;

    rtc_core dut (
        .clk(clk), .rst_n(rst_n),
        .en(en), .irq_en(irq_en),
        .load_pulse(load_pulse), .irq_clr_pulse(irq_clr_pulse),
        .divisor(divisor),
        .set_sec(set_sec), .set_min(set_min), .set_hour(set_hour),
        .set_day(set_day), .set_month(set_month), .set_year(set_year),
        .cur_sec(cur_sec), .cur_min(cur_min), .cur_hour(cur_hour),
        .cur_day(cur_day), .cur_month(cur_month), .cur_year(cur_year),
        .subsec_cnt(subsec_cnt), .irq_pending(irq_pending), .irq(irq)
    );

    task load_time_date(
        input [4:0] h, input [5:0] m, input [5:0] s,
        input [4:0] d, input [3:0] mo, input [11:0] y
    );
        begin
            @(negedge clk);
            set_hour = h; set_min = m; set_sec = s;
            set_day = d; set_month = mo; set_year = y;
            load_pulse = 1;
            @(negedge clk);
            load_pulse = 0;
        end
    endtask

    always @(posedge clk) begin
        if (irq) begin
            $display("[%0t] IRQ 1s: %02d:%02d:%02d - %02d/%02d/%04d",
                     $time, cur_hour, cur_min, cur_sec, cur_day, cur_month, cur_year);
            @(negedge clk);
            irq_clr_pulse = 1;
            @(negedge clk);
            irq_clr_pulse = 0;
        end
    end

    initial begin
        #30 rst_n = 1;
        en = 1;
        irq_en = 1;

        load_time_date(23, 59, 58, 28, 2, 2024);
        #300;

        load_time_date(23, 59, 58, 28, 2, 2026);
        #300;

        load_time_date(23, 59, 58, 31, 12, 2026);
        #300;

        $finish;
    end
endmodule