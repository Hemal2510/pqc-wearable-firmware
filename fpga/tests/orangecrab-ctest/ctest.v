`include "params.vh"

// ctest -- full 256-coefficient NTT self-test on real silicon.
// Loads all 256 inputs via controller's ext_* port (bypassing SPI),
// triggers the full forward NTT, reads back all 256 results, and
// compares against golden vectors from controller_vectors.txt.
// LED green = all 256 match. LED red = at least one mismatch.

module top (
    input  wire clk48,
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);

    reg [1:0] clkdiv = 2'd0;
    always @(posedge clk48) clkdiv <= clkdiv + 1'b1;
    wire clk = clkdiv[1];

    reg [3:0] rst_cnt = 4'd0;
    reg rst = 1'b1;
    always @(posedge clk) begin
        if (rst_cnt < 4'd10) begin
            rst_cnt <= rst_cnt + 1'b1;
            rst <= 1'b1;
        end else begin
            rst <= 1'b0;
        end
    end

    reg  start_i;
    wire done_o;
    reg  ext_we;
    reg  [`ADDR_WIDTH-1:0] ext_addr;
    reg  [15:0] ext_wdata;
    wire [15:0] ext_rdata;

    controller dut (
        .clk(clk), .rst(rst),
        .start_i(start_i), .done_o(done_o),
        .ext_we(ext_we), .ext_addr(ext_addr),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata)
    );

    reg [15:0] vec_in  [0:255];
    reg [15:0] vec_out [0:255];
    initial begin
        vec_in[0]=1925; vec_out[0]=156;
        vec_in[1]=744; vec_out[1]=2557;
        vec_in[2]=2982; vec_out[2]=2265;
        vec_in[3]=2368; vec_out[3]=178;
        vec_in[4]=1244; vec_out[4]=27;
        vec_in[5]=820; vec_out[5]=2730;
        vec_in[6]=2963; vec_out[6]=2259;
        vec_in[7]=1679; vec_out[7]=133;
        vec_in[8]=3101; vec_out[8]=1886;
        vec_in[9]=2935; vec_out[9]=1373;
        vec_in[10]=3107; vec_out[10]=1446;
        vec_in[11]=1086; vec_out[11]=77;
        vec_in[12]=2183; vec_out[12]=1008;
        vec_in[13]=1004; vec_out[13]=2191;
        vec_in[14]=2605; vec_out[14]=2388;
        vec_in[15]=3328; vec_out[15]=196;
        vec_in[16]=3011; vec_out[16]=1861;
        vec_in[17]=2041; vec_out[17]=2250;
        vec_in[18]=1450; vec_out[18]=2236;
        vec_in[19]=1703; vec_out[19]=2723;
        vec_in[20]=2159; vec_out[20]=178;
        vec_in[21]=2980; vec_out[21]=1534;
        vec_in[22]=2521; vec_out[22]=3181;
        vec_in[23]=893; vec_out[23]=898;
        vec_in[24]=1267; vec_out[24]=1859;
        vec_in[25]=2227; vec_out[25]=1036;
        vec_in[26]=2883; vec_out[26]=2031;
        vec_in[27]=1352; vec_out[27]=897;
        vec_in[28]=2127; vec_out[28]=1504;
        vec_in[29]=305; vec_out[29]=3066;
        vec_in[30]=2995; vec_out[30]=3234;
        vec_in[31]=3171; vec_out[31]=3307;
        vec_in[32]=845; vec_out[32]=735;
        vec_in[33]=2823; vec_out[33]=3020;
        vec_in[34]=3082; vec_out[34]=1973;
        vec_in[35]=2980; vec_out[35]=2739;
        vec_in[36]=1919; vec_out[36]=911;
        vec_in[37]=2904; vec_out[37]=1925;
        vec_in[38]=2672; vec_out[38]=1793;
        vec_in[39]=607; vec_out[39]=2595;
        vec_in[40]=2177; vec_out[40]=2879;
        vec_in[41]=870; vec_out[41]=851;
        vec_in[42]=1687; vec_out[42]=2719;
        vec_in[43]=239; vec_out[43]=2632;
        vec_in[44]=3156; vec_out[44]=651;
        vec_in[45]=1431; vec_out[45]=2174;
        vec_in[46]=2575; vec_out[46]=1640;
        vec_in[47]=1706; vec_out[47]=1157;
        vec_in[48]=1908; vec_out[48]=734;
        vec_in[49]=508; vec_out[49]=1755;
        vec_in[50]=2970; vec_out[50]=2194;
        vec_in[51]=3045; vec_out[51]=1308;
        vec_in[52]=569; vec_out[52]=43;
        vec_in[53]=3124; vec_out[53]=348;
        vec_in[54]=1339; vec_out[54]=81;
        vec_in[55]=1598; vec_out[55]=851;
        vec_in[56]=1355; vec_out[56]=1564;
        vec_in[57]=1414; vec_out[57]=2680;
        vec_in[58]=3250; vec_out[58]=2913;
        vec_in[59]=823; vec_out[59]=2656;
        vec_in[60]=1333; vec_out[60]=2539;
        vec_in[61]=1748; vec_out[61]=405;
        vec_in[62]=1697; vec_out[62]=1594;
        vec_in[63]=1296; vec_out[63]=3022;
        vec_in[64]=2325; vec_out[64]=1473;
        vec_in[65]=876; vec_out[65]=493;
        vec_in[66]=1666; vec_out[66]=721;
        vec_in[67]=938; vec_out[67]=156;
        vec_in[68]=837; vec_out[68]=476;
        vec_in[69]=165; vec_out[69]=2146;
        vec_in[70]=3071; vec_out[70]=981;
        vec_in[71]=922; vec_out[71]=1061;
        vec_in[72]=3120; vec_out[72]=1354;
        vec_in[73]=79; vec_out[73]=2537;
        vec_in[74]=1060; vec_out[74]=3200;
        vec_in[75]=2071; vec_out[75]=408;
        vec_in[76]=1307; vec_out[76]=711;
        vec_in[77]=3163; vec_out[77]=2147;
        vec_in[78]=2335; vec_out[78]=331;
        vec_in[79]=3294; vec_out[79]=2753;
        vec_in[80]=2888; vec_out[80]=330;
        vec_in[81]=1724; vec_out[81]=2470;
        vec_in[82]=2513; vec_out[82]=774;
        vec_in[83]=458; vec_out[83]=1169;
        vec_in[84]=1356; vec_out[84]=1921;
        vec_in[85]=2673; vec_out[85]=1830;
        vec_in[86]=2485; vec_out[86]=505;
        vec_in[87]=3196; vec_out[87]=1535;
        vec_in[88]=944; vec_out[88]=2915;
        vec_in[89]=966; vec_out[89]=650;
        vec_in[90]=1901; vec_out[90]=1090;
        vec_in[91]=1497; vec_out[91]=721;
        vec_in[92]=557; vec_out[92]=522;
        vec_in[93]=831; vec_out[93]=863;
        vec_in[94]=1510; vec_out[94]=108;
        vec_in[95]=2020; vec_out[95]=2794;
        vec_in[96]=2439; vec_out[96]=2617;
        vec_in[97]=2572; vec_out[97]=2936;
        vec_in[98]=579; vec_out[98]=2317;
        vec_in[99]=1072; vec_out[99]=734;
        vec_in[100]=1586; vec_out[100]=1417;
        vec_in[101]=2554; vec_out[101]=3186;
        vec_in[102]=1381; vec_out[102]=2446;
        vec_in[103]=1374; vec_out[103]=527;
        vec_in[104]=2902; vec_out[104]=1595;
        vec_in[105]=2919; vec_out[105]=479;
        vec_in[106]=1904; vec_out[106]=3166;
        vec_in[107]=695; vec_out[107]=1336;
        vec_in[108]=2801; vec_out[108]=3323;
        vec_in[109]=2849; vec_out[109]=2675;
        vec_in[110]=3144; vec_out[110]=3043;
        vec_in[111]=540; vec_out[111]=740;
        vec_in[112]=1359; vec_out[112]=1689;
        vec_in[113]=847; vec_out[113]=1994;
        vec_in[114]=2379; vec_out[114]=1852;
        vec_in[115]=2812; vec_out[115]=2990;
        vec_in[116]=268; vec_out[116]=1869;
        vec_in[117]=401; vec_out[117]=881;
        vec_in[118]=711; vec_out[118]=2640;
        vec_in[119]=17; vec_out[119]=174;
        vec_in[120]=617; vec_out[120]=3243;
        vec_in[121]=1794; vec_out[121]=2686;
        vec_in[122]=2882; vec_out[122]=1211;
        vec_in[123]=965; vec_out[123]=877;
        vec_in[124]=1434; vec_out[124]=2419;
        vec_in[125]=936; vec_out[125]=1733;
        vec_in[126]=333; vec_out[126]=3144;
        vec_in[127]=801; vec_out[127]=2509;
        vec_in[128]=3289; vec_out[128]=2852;
        vec_in[129]=1164; vec_out[129]=1696;
        vec_in[130]=980; vec_out[130]=552;
        vec_in[131]=2846; vec_out[131]=1293;
        vec_in[132]=1888; vec_out[132]=943;
        vec_in[133]=2464; vec_out[133]=2929;
        vec_in[134]=1079; vec_out[134]=1750;
        vec_in[135]=1974; vec_out[135]=78;
        vec_in[136]=2145; vec_out[136]=2675;
        vec_in[137]=1785; vec_out[137]=3170;
        vec_in[138]=2719; vec_out[138]=1331;
        vec_in[139]=1699; vec_out[139]=2133;
        vec_in[140]=823; vec_out[140]=400;
        vec_in[141]=290; vec_out[141]=1852;
        vec_in[142]=1234; vec_out[142]=705;
        vec_in[143]=1239; vec_out[143]=76;
        vec_in[144]=1140; vec_out[144]=1354;
        vec_in[145]=556; vec_out[145]=950;
        vec_in[146]=2312; vec_out[146]=2333;
        vec_in[147]=2709; vec_out[147]=1362;
        vec_in[148]=2995; vec_out[148]=981;
        vec_in[149]=1024; vec_out[149]=746;
        vec_in[150]=2159; vec_out[150]=2061;
        vec_in[151]=412; vec_out[151]=2804;
        vec_in[152]=2028; vec_out[152]=3297;
        vec_in[153]=895; vec_out[153]=2438;
        vec_in[154]=800; vec_out[154]=235;
        vec_in[155]=3212; vec_out[155]=2477;
        vec_in[156]=1591; vec_out[156]=715;
        vec_in[157]=721; vec_out[157]=13;
        vec_in[158]=2110; vec_out[158]=739;
        vec_in[159]=914; vec_out[159]=808;
        vec_in[160]=1310; vec_out[160]=178;
        vec_in[161]=1452; vec_out[161]=1852;
        vec_in[162]=3072; vec_out[162]=1195;
        vec_in[163]=2877; vec_out[163]=75;
        vec_in[164]=3275; vec_out[164]=3129;
        vec_in[165]=186; vec_out[165]=2167;
        vec_in[166]=2371; vec_out[166]=3176;
        vec_in[167]=2777; vec_out[167]=1705;
        vec_in[168]=2228; vec_out[168]=2672;
        vec_in[169]=1544; vec_out[169]=1291;
        vec_in[170]=3036; vec_out[170]=2604;
        vec_in[171]=2951; vec_out[171]=797;
        vec_in[172]=2594; vec_out[172]=1259;
        vec_in[173]=300; vec_out[173]=1815;
        vec_in[174]=485; vec_out[174]=910;
        vec_in[175]=940; vec_out[175]=667;
        vec_in[176]=228; vec_out[176]=2973;
        vec_in[177]=2120; vec_out[177]=3022;
        vec_in[178]=513; vec_out[178]=2987;
        vec_in[179]=861; vec_out[179]=725;
        vec_in[180]=2600; vec_out[180]=1136;
        vec_in[181]=2518; vec_out[181]=1073;
        vec_in[182]=359; vec_out[182]=774;
        vec_in[183]=2064; vec_out[183]=1630;
        vec_in[184]=711; vec_out[184]=249;
        vec_in[185]=967; vec_out[185]=2268;
        vec_in[186]=1999; vec_out[186]=1596;
        vec_in[187]=2391; vec_out[187]=1990;
        vec_in[188]=3272; vec_out[188]=399;
        vec_in[189]=2997; vec_out[189]=91;
        vec_in[190]=676; vec_out[190]=3198;
        vec_in[191]=663; vec_out[191]=1166;
        vec_in[192]=355; vec_out[192]=838;
        vec_in[193]=513; vec_out[193]=1023;
        vec_in[194]=2530; vec_out[194]=2776;
        vec_in[195]=427; vec_out[195]=963;
        vec_in[196]=3323; vec_out[196]=2732;
        vec_in[197]=2433; vec_out[197]=627;
        vec_in[198]=2300; vec_out[198]=2949;
        vec_in[199]=3327; vec_out[199]=1122;
        vec_in[200]=2475; vec_out[200]=1112;
        vec_in[201]=2586; vec_out[201]=1741;
        vec_in[202]=123; vec_out[202]=2364;
        vec_in[203]=2438; vec_out[203]=2037;
        vec_in[204]=442; vec_out[204]=2223;
        vec_in[205]=2293; vec_out[205]=595;
        vec_in[206]=736; vec_out[206]=2569;
        vec_in[207]=2229; vec_out[207]=1133;
        vec_in[208]=2860; vec_out[208]=2379;
        vec_in[209]=1289; vec_out[209]=1966;
        vec_in[210]=1; vec_out[210]=541;
        vec_in[211]=503; vec_out[211]=676;
        vec_in[212]=1150; vec_out[212]=920;
        vec_in[213]=118; vec_out[213]=1464;
        vec_in[214]=746; vec_out[214]=3142;
        vec_in[215]=251; vec_out[215]=2133;
        vec_in[216]=425; vec_out[216]=2434;
        vec_in[217]=2602; vec_out[217]=2733;
        vec_in[218]=2559; vec_out[218]=565;
        vec_in[219]=2758; vec_out[219]=56;
        vec_in[220]=2538; vec_out[220]=1413;
        vec_in[221]=3007; vec_out[221]=515;
        vec_in[222]=860; vec_out[222]=3151;
        vec_in[223]=2372; vec_out[223]=1109;
        vec_in[224]=851; vec_out[224]=451;
        vec_in[225]=2640; vec_out[225]=480;
        vec_in[226]=778; vec_out[226]=630;
        vec_in[227]=1888; vec_out[227]=1362;
        vec_in[228]=762; vec_out[228]=2629;
        vec_in[229]=1937; vec_out[229]=2840;
        vec_in[230]=1284; vec_out[230]=2284;
        vec_in[231]=1117; vec_out[231]=755;
        vec_in[232]=3000; vec_out[232]=2677;
        vec_in[233]=1859; vec_out[233]=1708;
        vec_in[234]=2598; vec_out[234]=1247;
        vec_in[235]=1798; vec_out[235]=1565;
        vec_in[236]=2932; vec_out[236]=13;
        vec_in[237]=3300; vec_out[237]=3127;
        vec_in[238]=889; vec_out[238]=1156;
        vec_in[239]=1639; vec_out[239]=16;
        vec_in[240]=2401; vec_out[240]=396;
        vec_in[241]=1838; vec_out[241]=1885;
        vec_in[242]=1713; vec_out[242]=3315;
        vec_in[243]=2434; vec_out[243]=2349;
        vec_in[244]=2879; vec_out[244]=3181;
        vec_in[245]=547; vec_out[245]=2488;
        vec_in[246]=858; vec_out[246]=1082;
        vec_in[247]=656; vec_out[247]=2636;
        vec_in[248]=1276; vec_out[248]=1807;
        vec_in[249]=1629; vec_out[249]=941;
        vec_in[250]=806; vec_out[250]=1571;
        vec_in[251]=3082; vec_out[251]=86;
        vec_in[252]=734; vec_out[252]=2974;
        vec_in[253]=1460; vec_out[253]=2575;
        vec_in[254]=1865; vec_out[254]=3004;
        vec_in[255]=2812; vec_out[255]=1112;
    end

    localparam S_LOAD=0, S_TRIG=1, S_WAIT=2, S_RB_ADDR=3, S_RB_W1=4, S_RB_W2=5, S_RB_CHK=6, S_RESULT=7;
    reg [3:0] state = S_LOAD;
    reg [8:0] idx = 9'd0;
    reg fail_flag = 1'b0;
    reg test_done = 1'b0;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state <= S_LOAD; idx <= 9'd0; ext_we <= 1'b0;
            ext_addr <= {`ADDR_WIDTH{1'b0}}; ext_wdata <= 16'd0;
            start_i <= 1'b0; fail_flag <= 1'b0; test_done <= 1'b0;
        end else begin
            case (state)
                S_LOAD: begin
                    if (idx < 9'd256) begin
                        ext_addr  <= idx[`ADDR_WIDTH-1:0];
                        ext_wdata <= vec_in[idx];
                        ext_we    <= 1'b1;
                        idx       <= idx + 1'b1;
                    end else begin
                        ext_we <= 1'b0;
                        idx    <= 9'd0;
                        state  <= S_TRIG;
                    end
                end
                S_TRIG: begin
                    start_i <= 1'b1;
                    state   <= S_WAIT;
                end
                S_WAIT: begin
                    start_i <= 1'b0;
                    if (done_o) begin
                        idx   <= 9'd0;
                        state <= S_RB_ADDR;
                    end
                end
                S_RB_ADDR: begin
                    if (idx < 9'd256) begin
                        ext_addr <= idx[`ADDR_WIDTH-1:0];
                        state    <= S_RB_W1;
                    end else begin
                        state <= S_RESULT;
                    end
                end
                S_RB_W1: state <= S_RB_W2;
                S_RB_W2: state <= S_RB_CHK;
                S_RB_CHK: begin
                    if (ext_rdata !== vec_out[idx]) fail_flag <= 1'b1;
                    idx   <= idx + 1'b1;
                    state <= S_RB_ADDR;
                end
                S_RESULT: begin
                    test_done <= 1'b1;
                end
                default: state <= S_LOAD;
            endcase
        end
    end

    assign led_green_n = ~(test_done & ~fail_flag);
    assign led_red_n   = ~(test_done & fail_flag);
    assign led_blue_n  = 1'b1;

endmodule