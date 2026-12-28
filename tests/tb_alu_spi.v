`timescale 1ns/1ps
// Run from the root folder. See README.md for the Icarus Verilog commands.
module tb_alu_spi;
    reg clk=0, ss_n=1, sck=0, mosi=0;
    wire miso, oe, osc_en;
    top dut(.clk(clk), .clk_en(osc_en), .spi_sck(sck), .spi_ss_n(ss_n),
            .spi_mosi(mosi), .spi_miso(miso), .spi_miso_oe(oe));
    always #10 clk=~clk;
    integer half_ns, ia, ib, iop, checked, errors, dump_file;
    reg [55:0] received;
    reg [39:0] expected;

    // Independent, integer-based reference. Signed flags are range tests.
    function [39:0] reference;
        input integer a,b,op;
        integer sa,sb,exact,r;
        reg [3:0] y;
        reg c,br,v;
        reg [7:0] status;
        begin
            sa = a >= 8 ? a-16 : a;
            sb = b >= 8 ? b-16 : b;
            exact=0; c=0; br=0; r=0;
            case (op)
                0: begin r=a+b; exact=sa+sb; c=r>15; end
                1: begin r=a-b; exact=sa-sb; c=a>=b; br=a<b; end
                2: r=a&b;
                3: r=a|b;
                4: r=a^b;
                5: r=15-a;
                6: begin r=a*2; c=r>15; end
                7: begin r=a/2; c=(a%2)!=0; end
            endcase
            v = exact < -8 || exact > 7;
            y = r & 15;
            status = 8'hc0 | (c?16:0) | (br?8:0) | ((y==0)?4:0) |
                     ((y>=8)?2:0) | (v?1:0);
            reference = {8'h58 | op[7:0], a[3:0], b[3:0],
                         4'd15-y, y, status, 8'hff-status};
        end
    endfunction

    task transaction;
        input [15:0] command;
        input integer nbits;
        integer k;
        reg [55:0] outbits;
        begin
            outbits={command,40'b0};
            received=0;
            #221;
            ss_n=0;
            #190;
            if (oe!==1) $fatal(1,"MISO not enabled during CS low");
            for (k=55;k>=56-nbits;k=k-1) begin
                mosi=outbits[k];
                #(half_ns);
                sck=1;
                received[k]=miso;
                #(half_ns);
                sck=0;
                if (k%8==0) #113;   // also exercise gaps between bytes
            end
            #175;
            ss_n=1;
            #105;
            if (oe!==0) $fatal(1,"MISO still enabled after CS high");
        end
    endtask

    initial begin
        half_ns=5000; checked=0; errors=0; dump_file=0;
        if ($test$plusargs("vectors"))
            dump_file=$fopen("spi_vectors.txt","w");
        #500;
        if (osc_en!==1 || oe!==0) $fatal(1,"Bad startup enables");
        transaction(16'ha0f1,56);
        if (received !== 56'h000058f1f0d42b) $fatal(1,"15+1 smoke test failed");
        transaction(16'hffff,56);
        if (received !== 0) $fatal(1,"Bad prefix was accepted");
        transaction(16'ha521,11); // interrupted request
        transaction(16'ha135,56);
        if (received[39:0] !== reference(3,5,1)) $fatal(1,"Abort recovery failed");
        transaction(16'ha212,31); // interrupted response
        transaction(16'ha071,56);
        if (received[39:0] !== reference(7,1,0)) $fatal(1,"Reply recovery failed");
        for (iop=0;iop<8;iop=iop+1)
          for (ia=0;ia<16;ia=ia+1)
            for (ib=0;ib<16;ib=ib+1) begin
                // Default to accelerated asynchronous SPI. +nominal uses 100 kHz.
                half_ns=$test$plusargs("nominal") ? 5000 : 237+((ia*11+ib*7+iop)%41);
                transaction({5'b10100,iop[2:0],ia[3:0],ib[3:0]},56);
                expected=reference(ia,ib,iop);
                if (received !== {16'd0,expected}) begin
                    errors=errors+1;
                    if(errors<=6) $display("op=%d a=%d b=%d got=%h expected=%h",
                                          iop,ia,ib,received,expected);
                end
                if (dump_file)
                  $fdisplay(dump_file,"%0d %0d %0d %014h",iop,ia,ib,received);
                checked=checked+1;
            end
        if (dump_file) $fclose(dump_file);
        if (errors) $fatal(1,"%0d of %0d cases failed",errors,checked);
        $display("PASS: %0d SPI/ALU cases, invalid prefix, abort recovery, output enable",checked);
        $finish;
    end
endmodule
