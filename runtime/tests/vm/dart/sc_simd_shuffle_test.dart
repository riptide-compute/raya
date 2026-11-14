// Splart (SP-008) guarding test: every Float32x4/Int32x4 shuffle and shuffleMix
// mask (256 each, constant at the call site so the VM lowers them) equals the
// lane-by-lane reference, bit for bit. Generated; see SPLART_PATCHES.md.

import 'dart:typed_data';

import 'package:expect/expect.dart';

@pragma('vm:never-inline')
Float32x4 f32Shuffle(Float32x4 v, int m) {
  switch (m) {
    case 0:
      return v.shuffle(0);
    case 1:
      return v.shuffle(1);
    case 2:
      return v.shuffle(2);
    case 3:
      return v.shuffle(3);
    case 4:
      return v.shuffle(4);
    case 5:
      return v.shuffle(5);
    case 6:
      return v.shuffle(6);
    case 7:
      return v.shuffle(7);
    case 8:
      return v.shuffle(8);
    case 9:
      return v.shuffle(9);
    case 10:
      return v.shuffle(10);
    case 11:
      return v.shuffle(11);
    case 12:
      return v.shuffle(12);
    case 13:
      return v.shuffle(13);
    case 14:
      return v.shuffle(14);
    case 15:
      return v.shuffle(15);
    case 16:
      return v.shuffle(16);
    case 17:
      return v.shuffle(17);
    case 18:
      return v.shuffle(18);
    case 19:
      return v.shuffle(19);
    case 20:
      return v.shuffle(20);
    case 21:
      return v.shuffle(21);
    case 22:
      return v.shuffle(22);
    case 23:
      return v.shuffle(23);
    case 24:
      return v.shuffle(24);
    case 25:
      return v.shuffle(25);
    case 26:
      return v.shuffle(26);
    case 27:
      return v.shuffle(27);
    case 28:
      return v.shuffle(28);
    case 29:
      return v.shuffle(29);
    case 30:
      return v.shuffle(30);
    case 31:
      return v.shuffle(31);
    case 32:
      return v.shuffle(32);
    case 33:
      return v.shuffle(33);
    case 34:
      return v.shuffle(34);
    case 35:
      return v.shuffle(35);
    case 36:
      return v.shuffle(36);
    case 37:
      return v.shuffle(37);
    case 38:
      return v.shuffle(38);
    case 39:
      return v.shuffle(39);
    case 40:
      return v.shuffle(40);
    case 41:
      return v.shuffle(41);
    case 42:
      return v.shuffle(42);
    case 43:
      return v.shuffle(43);
    case 44:
      return v.shuffle(44);
    case 45:
      return v.shuffle(45);
    case 46:
      return v.shuffle(46);
    case 47:
      return v.shuffle(47);
    case 48:
      return v.shuffle(48);
    case 49:
      return v.shuffle(49);
    case 50:
      return v.shuffle(50);
    case 51:
      return v.shuffle(51);
    case 52:
      return v.shuffle(52);
    case 53:
      return v.shuffle(53);
    case 54:
      return v.shuffle(54);
    case 55:
      return v.shuffle(55);
    case 56:
      return v.shuffle(56);
    case 57:
      return v.shuffle(57);
    case 58:
      return v.shuffle(58);
    case 59:
      return v.shuffle(59);
    case 60:
      return v.shuffle(60);
    case 61:
      return v.shuffle(61);
    case 62:
      return v.shuffle(62);
    case 63:
      return v.shuffle(63);
    case 64:
      return v.shuffle(64);
    case 65:
      return v.shuffle(65);
    case 66:
      return v.shuffle(66);
    case 67:
      return v.shuffle(67);
    case 68:
      return v.shuffle(68);
    case 69:
      return v.shuffle(69);
    case 70:
      return v.shuffle(70);
    case 71:
      return v.shuffle(71);
    case 72:
      return v.shuffle(72);
    case 73:
      return v.shuffle(73);
    case 74:
      return v.shuffle(74);
    case 75:
      return v.shuffle(75);
    case 76:
      return v.shuffle(76);
    case 77:
      return v.shuffle(77);
    case 78:
      return v.shuffle(78);
    case 79:
      return v.shuffle(79);
    case 80:
      return v.shuffle(80);
    case 81:
      return v.shuffle(81);
    case 82:
      return v.shuffle(82);
    case 83:
      return v.shuffle(83);
    case 84:
      return v.shuffle(84);
    case 85:
      return v.shuffle(85);
    case 86:
      return v.shuffle(86);
    case 87:
      return v.shuffle(87);
    case 88:
      return v.shuffle(88);
    case 89:
      return v.shuffle(89);
    case 90:
      return v.shuffle(90);
    case 91:
      return v.shuffle(91);
    case 92:
      return v.shuffle(92);
    case 93:
      return v.shuffle(93);
    case 94:
      return v.shuffle(94);
    case 95:
      return v.shuffle(95);
    case 96:
      return v.shuffle(96);
    case 97:
      return v.shuffle(97);
    case 98:
      return v.shuffle(98);
    case 99:
      return v.shuffle(99);
    case 100:
      return v.shuffle(100);
    case 101:
      return v.shuffle(101);
    case 102:
      return v.shuffle(102);
    case 103:
      return v.shuffle(103);
    case 104:
      return v.shuffle(104);
    case 105:
      return v.shuffle(105);
    case 106:
      return v.shuffle(106);
    case 107:
      return v.shuffle(107);
    case 108:
      return v.shuffle(108);
    case 109:
      return v.shuffle(109);
    case 110:
      return v.shuffle(110);
    case 111:
      return v.shuffle(111);
    case 112:
      return v.shuffle(112);
    case 113:
      return v.shuffle(113);
    case 114:
      return v.shuffle(114);
    case 115:
      return v.shuffle(115);
    case 116:
      return v.shuffle(116);
    case 117:
      return v.shuffle(117);
    case 118:
      return v.shuffle(118);
    case 119:
      return v.shuffle(119);
    case 120:
      return v.shuffle(120);
    case 121:
      return v.shuffle(121);
    case 122:
      return v.shuffle(122);
    case 123:
      return v.shuffle(123);
    case 124:
      return v.shuffle(124);
    case 125:
      return v.shuffle(125);
    case 126:
      return v.shuffle(126);
    case 127:
      return v.shuffle(127);
    case 128:
      return v.shuffle(128);
    case 129:
      return v.shuffle(129);
    case 130:
      return v.shuffle(130);
    case 131:
      return v.shuffle(131);
    case 132:
      return v.shuffle(132);
    case 133:
      return v.shuffle(133);
    case 134:
      return v.shuffle(134);
    case 135:
      return v.shuffle(135);
    case 136:
      return v.shuffle(136);
    case 137:
      return v.shuffle(137);
    case 138:
      return v.shuffle(138);
    case 139:
      return v.shuffle(139);
    case 140:
      return v.shuffle(140);
    case 141:
      return v.shuffle(141);
    case 142:
      return v.shuffle(142);
    case 143:
      return v.shuffle(143);
    case 144:
      return v.shuffle(144);
    case 145:
      return v.shuffle(145);
    case 146:
      return v.shuffle(146);
    case 147:
      return v.shuffle(147);
    case 148:
      return v.shuffle(148);
    case 149:
      return v.shuffle(149);
    case 150:
      return v.shuffle(150);
    case 151:
      return v.shuffle(151);
    case 152:
      return v.shuffle(152);
    case 153:
      return v.shuffle(153);
    case 154:
      return v.shuffle(154);
    case 155:
      return v.shuffle(155);
    case 156:
      return v.shuffle(156);
    case 157:
      return v.shuffle(157);
    case 158:
      return v.shuffle(158);
    case 159:
      return v.shuffle(159);
    case 160:
      return v.shuffle(160);
    case 161:
      return v.shuffle(161);
    case 162:
      return v.shuffle(162);
    case 163:
      return v.shuffle(163);
    case 164:
      return v.shuffle(164);
    case 165:
      return v.shuffle(165);
    case 166:
      return v.shuffle(166);
    case 167:
      return v.shuffle(167);
    case 168:
      return v.shuffle(168);
    case 169:
      return v.shuffle(169);
    case 170:
      return v.shuffle(170);
    case 171:
      return v.shuffle(171);
    case 172:
      return v.shuffle(172);
    case 173:
      return v.shuffle(173);
    case 174:
      return v.shuffle(174);
    case 175:
      return v.shuffle(175);
    case 176:
      return v.shuffle(176);
    case 177:
      return v.shuffle(177);
    case 178:
      return v.shuffle(178);
    case 179:
      return v.shuffle(179);
    case 180:
      return v.shuffle(180);
    case 181:
      return v.shuffle(181);
    case 182:
      return v.shuffle(182);
    case 183:
      return v.shuffle(183);
    case 184:
      return v.shuffle(184);
    case 185:
      return v.shuffle(185);
    case 186:
      return v.shuffle(186);
    case 187:
      return v.shuffle(187);
    case 188:
      return v.shuffle(188);
    case 189:
      return v.shuffle(189);
    case 190:
      return v.shuffle(190);
    case 191:
      return v.shuffle(191);
    case 192:
      return v.shuffle(192);
    case 193:
      return v.shuffle(193);
    case 194:
      return v.shuffle(194);
    case 195:
      return v.shuffle(195);
    case 196:
      return v.shuffle(196);
    case 197:
      return v.shuffle(197);
    case 198:
      return v.shuffle(198);
    case 199:
      return v.shuffle(199);
    case 200:
      return v.shuffle(200);
    case 201:
      return v.shuffle(201);
    case 202:
      return v.shuffle(202);
    case 203:
      return v.shuffle(203);
    case 204:
      return v.shuffle(204);
    case 205:
      return v.shuffle(205);
    case 206:
      return v.shuffle(206);
    case 207:
      return v.shuffle(207);
    case 208:
      return v.shuffle(208);
    case 209:
      return v.shuffle(209);
    case 210:
      return v.shuffle(210);
    case 211:
      return v.shuffle(211);
    case 212:
      return v.shuffle(212);
    case 213:
      return v.shuffle(213);
    case 214:
      return v.shuffle(214);
    case 215:
      return v.shuffle(215);
    case 216:
      return v.shuffle(216);
    case 217:
      return v.shuffle(217);
    case 218:
      return v.shuffle(218);
    case 219:
      return v.shuffle(219);
    case 220:
      return v.shuffle(220);
    case 221:
      return v.shuffle(221);
    case 222:
      return v.shuffle(222);
    case 223:
      return v.shuffle(223);
    case 224:
      return v.shuffle(224);
    case 225:
      return v.shuffle(225);
    case 226:
      return v.shuffle(226);
    case 227:
      return v.shuffle(227);
    case 228:
      return v.shuffle(228);
    case 229:
      return v.shuffle(229);
    case 230:
      return v.shuffle(230);
    case 231:
      return v.shuffle(231);
    case 232:
      return v.shuffle(232);
    case 233:
      return v.shuffle(233);
    case 234:
      return v.shuffle(234);
    case 235:
      return v.shuffle(235);
    case 236:
      return v.shuffle(236);
    case 237:
      return v.shuffle(237);
    case 238:
      return v.shuffle(238);
    case 239:
      return v.shuffle(239);
    case 240:
      return v.shuffle(240);
    case 241:
      return v.shuffle(241);
    case 242:
      return v.shuffle(242);
    case 243:
      return v.shuffle(243);
    case 244:
      return v.shuffle(244);
    case 245:
      return v.shuffle(245);
    case 246:
      return v.shuffle(246);
    case 247:
      return v.shuffle(247);
    case 248:
      return v.shuffle(248);
    case 249:
      return v.shuffle(249);
    case 250:
      return v.shuffle(250);
    case 251:
      return v.shuffle(251);
    case 252:
      return v.shuffle(252);
    case 253:
      return v.shuffle(253);
    case 254:
      return v.shuffle(254);
    case 255:
      return v.shuffle(255);
  }
  throw ArgumentError(m);
}

@pragma('vm:never-inline')
Int32x4 i32Shuffle(Int32x4 v, int m) {
  switch (m) {
    case 0:
      return v.shuffle(0);
    case 1:
      return v.shuffle(1);
    case 2:
      return v.shuffle(2);
    case 3:
      return v.shuffle(3);
    case 4:
      return v.shuffle(4);
    case 5:
      return v.shuffle(5);
    case 6:
      return v.shuffle(6);
    case 7:
      return v.shuffle(7);
    case 8:
      return v.shuffle(8);
    case 9:
      return v.shuffle(9);
    case 10:
      return v.shuffle(10);
    case 11:
      return v.shuffle(11);
    case 12:
      return v.shuffle(12);
    case 13:
      return v.shuffle(13);
    case 14:
      return v.shuffle(14);
    case 15:
      return v.shuffle(15);
    case 16:
      return v.shuffle(16);
    case 17:
      return v.shuffle(17);
    case 18:
      return v.shuffle(18);
    case 19:
      return v.shuffle(19);
    case 20:
      return v.shuffle(20);
    case 21:
      return v.shuffle(21);
    case 22:
      return v.shuffle(22);
    case 23:
      return v.shuffle(23);
    case 24:
      return v.shuffle(24);
    case 25:
      return v.shuffle(25);
    case 26:
      return v.shuffle(26);
    case 27:
      return v.shuffle(27);
    case 28:
      return v.shuffle(28);
    case 29:
      return v.shuffle(29);
    case 30:
      return v.shuffle(30);
    case 31:
      return v.shuffle(31);
    case 32:
      return v.shuffle(32);
    case 33:
      return v.shuffle(33);
    case 34:
      return v.shuffle(34);
    case 35:
      return v.shuffle(35);
    case 36:
      return v.shuffle(36);
    case 37:
      return v.shuffle(37);
    case 38:
      return v.shuffle(38);
    case 39:
      return v.shuffle(39);
    case 40:
      return v.shuffle(40);
    case 41:
      return v.shuffle(41);
    case 42:
      return v.shuffle(42);
    case 43:
      return v.shuffle(43);
    case 44:
      return v.shuffle(44);
    case 45:
      return v.shuffle(45);
    case 46:
      return v.shuffle(46);
    case 47:
      return v.shuffle(47);
    case 48:
      return v.shuffle(48);
    case 49:
      return v.shuffle(49);
    case 50:
      return v.shuffle(50);
    case 51:
      return v.shuffle(51);
    case 52:
      return v.shuffle(52);
    case 53:
      return v.shuffle(53);
    case 54:
      return v.shuffle(54);
    case 55:
      return v.shuffle(55);
    case 56:
      return v.shuffle(56);
    case 57:
      return v.shuffle(57);
    case 58:
      return v.shuffle(58);
    case 59:
      return v.shuffle(59);
    case 60:
      return v.shuffle(60);
    case 61:
      return v.shuffle(61);
    case 62:
      return v.shuffle(62);
    case 63:
      return v.shuffle(63);
    case 64:
      return v.shuffle(64);
    case 65:
      return v.shuffle(65);
    case 66:
      return v.shuffle(66);
    case 67:
      return v.shuffle(67);
    case 68:
      return v.shuffle(68);
    case 69:
      return v.shuffle(69);
    case 70:
      return v.shuffle(70);
    case 71:
      return v.shuffle(71);
    case 72:
      return v.shuffle(72);
    case 73:
      return v.shuffle(73);
    case 74:
      return v.shuffle(74);
    case 75:
      return v.shuffle(75);
    case 76:
      return v.shuffle(76);
    case 77:
      return v.shuffle(77);
    case 78:
      return v.shuffle(78);
    case 79:
      return v.shuffle(79);
    case 80:
      return v.shuffle(80);
    case 81:
      return v.shuffle(81);
    case 82:
      return v.shuffle(82);
    case 83:
      return v.shuffle(83);
    case 84:
      return v.shuffle(84);
    case 85:
      return v.shuffle(85);
    case 86:
      return v.shuffle(86);
    case 87:
      return v.shuffle(87);
    case 88:
      return v.shuffle(88);
    case 89:
      return v.shuffle(89);
    case 90:
      return v.shuffle(90);
    case 91:
      return v.shuffle(91);
    case 92:
      return v.shuffle(92);
    case 93:
      return v.shuffle(93);
    case 94:
      return v.shuffle(94);
    case 95:
      return v.shuffle(95);
    case 96:
      return v.shuffle(96);
    case 97:
      return v.shuffle(97);
    case 98:
      return v.shuffle(98);
    case 99:
      return v.shuffle(99);
    case 100:
      return v.shuffle(100);
    case 101:
      return v.shuffle(101);
    case 102:
      return v.shuffle(102);
    case 103:
      return v.shuffle(103);
    case 104:
      return v.shuffle(104);
    case 105:
      return v.shuffle(105);
    case 106:
      return v.shuffle(106);
    case 107:
      return v.shuffle(107);
    case 108:
      return v.shuffle(108);
    case 109:
      return v.shuffle(109);
    case 110:
      return v.shuffle(110);
    case 111:
      return v.shuffle(111);
    case 112:
      return v.shuffle(112);
    case 113:
      return v.shuffle(113);
    case 114:
      return v.shuffle(114);
    case 115:
      return v.shuffle(115);
    case 116:
      return v.shuffle(116);
    case 117:
      return v.shuffle(117);
    case 118:
      return v.shuffle(118);
    case 119:
      return v.shuffle(119);
    case 120:
      return v.shuffle(120);
    case 121:
      return v.shuffle(121);
    case 122:
      return v.shuffle(122);
    case 123:
      return v.shuffle(123);
    case 124:
      return v.shuffle(124);
    case 125:
      return v.shuffle(125);
    case 126:
      return v.shuffle(126);
    case 127:
      return v.shuffle(127);
    case 128:
      return v.shuffle(128);
    case 129:
      return v.shuffle(129);
    case 130:
      return v.shuffle(130);
    case 131:
      return v.shuffle(131);
    case 132:
      return v.shuffle(132);
    case 133:
      return v.shuffle(133);
    case 134:
      return v.shuffle(134);
    case 135:
      return v.shuffle(135);
    case 136:
      return v.shuffle(136);
    case 137:
      return v.shuffle(137);
    case 138:
      return v.shuffle(138);
    case 139:
      return v.shuffle(139);
    case 140:
      return v.shuffle(140);
    case 141:
      return v.shuffle(141);
    case 142:
      return v.shuffle(142);
    case 143:
      return v.shuffle(143);
    case 144:
      return v.shuffle(144);
    case 145:
      return v.shuffle(145);
    case 146:
      return v.shuffle(146);
    case 147:
      return v.shuffle(147);
    case 148:
      return v.shuffle(148);
    case 149:
      return v.shuffle(149);
    case 150:
      return v.shuffle(150);
    case 151:
      return v.shuffle(151);
    case 152:
      return v.shuffle(152);
    case 153:
      return v.shuffle(153);
    case 154:
      return v.shuffle(154);
    case 155:
      return v.shuffle(155);
    case 156:
      return v.shuffle(156);
    case 157:
      return v.shuffle(157);
    case 158:
      return v.shuffle(158);
    case 159:
      return v.shuffle(159);
    case 160:
      return v.shuffle(160);
    case 161:
      return v.shuffle(161);
    case 162:
      return v.shuffle(162);
    case 163:
      return v.shuffle(163);
    case 164:
      return v.shuffle(164);
    case 165:
      return v.shuffle(165);
    case 166:
      return v.shuffle(166);
    case 167:
      return v.shuffle(167);
    case 168:
      return v.shuffle(168);
    case 169:
      return v.shuffle(169);
    case 170:
      return v.shuffle(170);
    case 171:
      return v.shuffle(171);
    case 172:
      return v.shuffle(172);
    case 173:
      return v.shuffle(173);
    case 174:
      return v.shuffle(174);
    case 175:
      return v.shuffle(175);
    case 176:
      return v.shuffle(176);
    case 177:
      return v.shuffle(177);
    case 178:
      return v.shuffle(178);
    case 179:
      return v.shuffle(179);
    case 180:
      return v.shuffle(180);
    case 181:
      return v.shuffle(181);
    case 182:
      return v.shuffle(182);
    case 183:
      return v.shuffle(183);
    case 184:
      return v.shuffle(184);
    case 185:
      return v.shuffle(185);
    case 186:
      return v.shuffle(186);
    case 187:
      return v.shuffle(187);
    case 188:
      return v.shuffle(188);
    case 189:
      return v.shuffle(189);
    case 190:
      return v.shuffle(190);
    case 191:
      return v.shuffle(191);
    case 192:
      return v.shuffle(192);
    case 193:
      return v.shuffle(193);
    case 194:
      return v.shuffle(194);
    case 195:
      return v.shuffle(195);
    case 196:
      return v.shuffle(196);
    case 197:
      return v.shuffle(197);
    case 198:
      return v.shuffle(198);
    case 199:
      return v.shuffle(199);
    case 200:
      return v.shuffle(200);
    case 201:
      return v.shuffle(201);
    case 202:
      return v.shuffle(202);
    case 203:
      return v.shuffle(203);
    case 204:
      return v.shuffle(204);
    case 205:
      return v.shuffle(205);
    case 206:
      return v.shuffle(206);
    case 207:
      return v.shuffle(207);
    case 208:
      return v.shuffle(208);
    case 209:
      return v.shuffle(209);
    case 210:
      return v.shuffle(210);
    case 211:
      return v.shuffle(211);
    case 212:
      return v.shuffle(212);
    case 213:
      return v.shuffle(213);
    case 214:
      return v.shuffle(214);
    case 215:
      return v.shuffle(215);
    case 216:
      return v.shuffle(216);
    case 217:
      return v.shuffle(217);
    case 218:
      return v.shuffle(218);
    case 219:
      return v.shuffle(219);
    case 220:
      return v.shuffle(220);
    case 221:
      return v.shuffle(221);
    case 222:
      return v.shuffle(222);
    case 223:
      return v.shuffle(223);
    case 224:
      return v.shuffle(224);
    case 225:
      return v.shuffle(225);
    case 226:
      return v.shuffle(226);
    case 227:
      return v.shuffle(227);
    case 228:
      return v.shuffle(228);
    case 229:
      return v.shuffle(229);
    case 230:
      return v.shuffle(230);
    case 231:
      return v.shuffle(231);
    case 232:
      return v.shuffle(232);
    case 233:
      return v.shuffle(233);
    case 234:
      return v.shuffle(234);
    case 235:
      return v.shuffle(235);
    case 236:
      return v.shuffle(236);
    case 237:
      return v.shuffle(237);
    case 238:
      return v.shuffle(238);
    case 239:
      return v.shuffle(239);
    case 240:
      return v.shuffle(240);
    case 241:
      return v.shuffle(241);
    case 242:
      return v.shuffle(242);
    case 243:
      return v.shuffle(243);
    case 244:
      return v.shuffle(244);
    case 245:
      return v.shuffle(245);
    case 246:
      return v.shuffle(246);
    case 247:
      return v.shuffle(247);
    case 248:
      return v.shuffle(248);
    case 249:
      return v.shuffle(249);
    case 250:
      return v.shuffle(250);
    case 251:
      return v.shuffle(251);
    case 252:
      return v.shuffle(252);
    case 253:
      return v.shuffle(253);
    case 254:
      return v.shuffle(254);
    case 255:
      return v.shuffle(255);
  }
  throw ArgumentError(m);
}

@pragma('vm:never-inline')
Float32x4 f32Mix(Float32x4 a, Float32x4 b, int m) {
  switch (m) {
    case 0:
      return a.shuffleMix(b, 0);
    case 1:
      return a.shuffleMix(b, 1);
    case 2:
      return a.shuffleMix(b, 2);
    case 3:
      return a.shuffleMix(b, 3);
    case 4:
      return a.shuffleMix(b, 4);
    case 5:
      return a.shuffleMix(b, 5);
    case 6:
      return a.shuffleMix(b, 6);
    case 7:
      return a.shuffleMix(b, 7);
    case 8:
      return a.shuffleMix(b, 8);
    case 9:
      return a.shuffleMix(b, 9);
    case 10:
      return a.shuffleMix(b, 10);
    case 11:
      return a.shuffleMix(b, 11);
    case 12:
      return a.shuffleMix(b, 12);
    case 13:
      return a.shuffleMix(b, 13);
    case 14:
      return a.shuffleMix(b, 14);
    case 15:
      return a.shuffleMix(b, 15);
    case 16:
      return a.shuffleMix(b, 16);
    case 17:
      return a.shuffleMix(b, 17);
    case 18:
      return a.shuffleMix(b, 18);
    case 19:
      return a.shuffleMix(b, 19);
    case 20:
      return a.shuffleMix(b, 20);
    case 21:
      return a.shuffleMix(b, 21);
    case 22:
      return a.shuffleMix(b, 22);
    case 23:
      return a.shuffleMix(b, 23);
    case 24:
      return a.shuffleMix(b, 24);
    case 25:
      return a.shuffleMix(b, 25);
    case 26:
      return a.shuffleMix(b, 26);
    case 27:
      return a.shuffleMix(b, 27);
    case 28:
      return a.shuffleMix(b, 28);
    case 29:
      return a.shuffleMix(b, 29);
    case 30:
      return a.shuffleMix(b, 30);
    case 31:
      return a.shuffleMix(b, 31);
    case 32:
      return a.shuffleMix(b, 32);
    case 33:
      return a.shuffleMix(b, 33);
    case 34:
      return a.shuffleMix(b, 34);
    case 35:
      return a.shuffleMix(b, 35);
    case 36:
      return a.shuffleMix(b, 36);
    case 37:
      return a.shuffleMix(b, 37);
    case 38:
      return a.shuffleMix(b, 38);
    case 39:
      return a.shuffleMix(b, 39);
    case 40:
      return a.shuffleMix(b, 40);
    case 41:
      return a.shuffleMix(b, 41);
    case 42:
      return a.shuffleMix(b, 42);
    case 43:
      return a.shuffleMix(b, 43);
    case 44:
      return a.shuffleMix(b, 44);
    case 45:
      return a.shuffleMix(b, 45);
    case 46:
      return a.shuffleMix(b, 46);
    case 47:
      return a.shuffleMix(b, 47);
    case 48:
      return a.shuffleMix(b, 48);
    case 49:
      return a.shuffleMix(b, 49);
    case 50:
      return a.shuffleMix(b, 50);
    case 51:
      return a.shuffleMix(b, 51);
    case 52:
      return a.shuffleMix(b, 52);
    case 53:
      return a.shuffleMix(b, 53);
    case 54:
      return a.shuffleMix(b, 54);
    case 55:
      return a.shuffleMix(b, 55);
    case 56:
      return a.shuffleMix(b, 56);
    case 57:
      return a.shuffleMix(b, 57);
    case 58:
      return a.shuffleMix(b, 58);
    case 59:
      return a.shuffleMix(b, 59);
    case 60:
      return a.shuffleMix(b, 60);
    case 61:
      return a.shuffleMix(b, 61);
    case 62:
      return a.shuffleMix(b, 62);
    case 63:
      return a.shuffleMix(b, 63);
    case 64:
      return a.shuffleMix(b, 64);
    case 65:
      return a.shuffleMix(b, 65);
    case 66:
      return a.shuffleMix(b, 66);
    case 67:
      return a.shuffleMix(b, 67);
    case 68:
      return a.shuffleMix(b, 68);
    case 69:
      return a.shuffleMix(b, 69);
    case 70:
      return a.shuffleMix(b, 70);
    case 71:
      return a.shuffleMix(b, 71);
    case 72:
      return a.shuffleMix(b, 72);
    case 73:
      return a.shuffleMix(b, 73);
    case 74:
      return a.shuffleMix(b, 74);
    case 75:
      return a.shuffleMix(b, 75);
    case 76:
      return a.shuffleMix(b, 76);
    case 77:
      return a.shuffleMix(b, 77);
    case 78:
      return a.shuffleMix(b, 78);
    case 79:
      return a.shuffleMix(b, 79);
    case 80:
      return a.shuffleMix(b, 80);
    case 81:
      return a.shuffleMix(b, 81);
    case 82:
      return a.shuffleMix(b, 82);
    case 83:
      return a.shuffleMix(b, 83);
    case 84:
      return a.shuffleMix(b, 84);
    case 85:
      return a.shuffleMix(b, 85);
    case 86:
      return a.shuffleMix(b, 86);
    case 87:
      return a.shuffleMix(b, 87);
    case 88:
      return a.shuffleMix(b, 88);
    case 89:
      return a.shuffleMix(b, 89);
    case 90:
      return a.shuffleMix(b, 90);
    case 91:
      return a.shuffleMix(b, 91);
    case 92:
      return a.shuffleMix(b, 92);
    case 93:
      return a.shuffleMix(b, 93);
    case 94:
      return a.shuffleMix(b, 94);
    case 95:
      return a.shuffleMix(b, 95);
    case 96:
      return a.shuffleMix(b, 96);
    case 97:
      return a.shuffleMix(b, 97);
    case 98:
      return a.shuffleMix(b, 98);
    case 99:
      return a.shuffleMix(b, 99);
    case 100:
      return a.shuffleMix(b, 100);
    case 101:
      return a.shuffleMix(b, 101);
    case 102:
      return a.shuffleMix(b, 102);
    case 103:
      return a.shuffleMix(b, 103);
    case 104:
      return a.shuffleMix(b, 104);
    case 105:
      return a.shuffleMix(b, 105);
    case 106:
      return a.shuffleMix(b, 106);
    case 107:
      return a.shuffleMix(b, 107);
    case 108:
      return a.shuffleMix(b, 108);
    case 109:
      return a.shuffleMix(b, 109);
    case 110:
      return a.shuffleMix(b, 110);
    case 111:
      return a.shuffleMix(b, 111);
    case 112:
      return a.shuffleMix(b, 112);
    case 113:
      return a.shuffleMix(b, 113);
    case 114:
      return a.shuffleMix(b, 114);
    case 115:
      return a.shuffleMix(b, 115);
    case 116:
      return a.shuffleMix(b, 116);
    case 117:
      return a.shuffleMix(b, 117);
    case 118:
      return a.shuffleMix(b, 118);
    case 119:
      return a.shuffleMix(b, 119);
    case 120:
      return a.shuffleMix(b, 120);
    case 121:
      return a.shuffleMix(b, 121);
    case 122:
      return a.shuffleMix(b, 122);
    case 123:
      return a.shuffleMix(b, 123);
    case 124:
      return a.shuffleMix(b, 124);
    case 125:
      return a.shuffleMix(b, 125);
    case 126:
      return a.shuffleMix(b, 126);
    case 127:
      return a.shuffleMix(b, 127);
    case 128:
      return a.shuffleMix(b, 128);
    case 129:
      return a.shuffleMix(b, 129);
    case 130:
      return a.shuffleMix(b, 130);
    case 131:
      return a.shuffleMix(b, 131);
    case 132:
      return a.shuffleMix(b, 132);
    case 133:
      return a.shuffleMix(b, 133);
    case 134:
      return a.shuffleMix(b, 134);
    case 135:
      return a.shuffleMix(b, 135);
    case 136:
      return a.shuffleMix(b, 136);
    case 137:
      return a.shuffleMix(b, 137);
    case 138:
      return a.shuffleMix(b, 138);
    case 139:
      return a.shuffleMix(b, 139);
    case 140:
      return a.shuffleMix(b, 140);
    case 141:
      return a.shuffleMix(b, 141);
    case 142:
      return a.shuffleMix(b, 142);
    case 143:
      return a.shuffleMix(b, 143);
    case 144:
      return a.shuffleMix(b, 144);
    case 145:
      return a.shuffleMix(b, 145);
    case 146:
      return a.shuffleMix(b, 146);
    case 147:
      return a.shuffleMix(b, 147);
    case 148:
      return a.shuffleMix(b, 148);
    case 149:
      return a.shuffleMix(b, 149);
    case 150:
      return a.shuffleMix(b, 150);
    case 151:
      return a.shuffleMix(b, 151);
    case 152:
      return a.shuffleMix(b, 152);
    case 153:
      return a.shuffleMix(b, 153);
    case 154:
      return a.shuffleMix(b, 154);
    case 155:
      return a.shuffleMix(b, 155);
    case 156:
      return a.shuffleMix(b, 156);
    case 157:
      return a.shuffleMix(b, 157);
    case 158:
      return a.shuffleMix(b, 158);
    case 159:
      return a.shuffleMix(b, 159);
    case 160:
      return a.shuffleMix(b, 160);
    case 161:
      return a.shuffleMix(b, 161);
    case 162:
      return a.shuffleMix(b, 162);
    case 163:
      return a.shuffleMix(b, 163);
    case 164:
      return a.shuffleMix(b, 164);
    case 165:
      return a.shuffleMix(b, 165);
    case 166:
      return a.shuffleMix(b, 166);
    case 167:
      return a.shuffleMix(b, 167);
    case 168:
      return a.shuffleMix(b, 168);
    case 169:
      return a.shuffleMix(b, 169);
    case 170:
      return a.shuffleMix(b, 170);
    case 171:
      return a.shuffleMix(b, 171);
    case 172:
      return a.shuffleMix(b, 172);
    case 173:
      return a.shuffleMix(b, 173);
    case 174:
      return a.shuffleMix(b, 174);
    case 175:
      return a.shuffleMix(b, 175);
    case 176:
      return a.shuffleMix(b, 176);
    case 177:
      return a.shuffleMix(b, 177);
    case 178:
      return a.shuffleMix(b, 178);
    case 179:
      return a.shuffleMix(b, 179);
    case 180:
      return a.shuffleMix(b, 180);
    case 181:
      return a.shuffleMix(b, 181);
    case 182:
      return a.shuffleMix(b, 182);
    case 183:
      return a.shuffleMix(b, 183);
    case 184:
      return a.shuffleMix(b, 184);
    case 185:
      return a.shuffleMix(b, 185);
    case 186:
      return a.shuffleMix(b, 186);
    case 187:
      return a.shuffleMix(b, 187);
    case 188:
      return a.shuffleMix(b, 188);
    case 189:
      return a.shuffleMix(b, 189);
    case 190:
      return a.shuffleMix(b, 190);
    case 191:
      return a.shuffleMix(b, 191);
    case 192:
      return a.shuffleMix(b, 192);
    case 193:
      return a.shuffleMix(b, 193);
    case 194:
      return a.shuffleMix(b, 194);
    case 195:
      return a.shuffleMix(b, 195);
    case 196:
      return a.shuffleMix(b, 196);
    case 197:
      return a.shuffleMix(b, 197);
    case 198:
      return a.shuffleMix(b, 198);
    case 199:
      return a.shuffleMix(b, 199);
    case 200:
      return a.shuffleMix(b, 200);
    case 201:
      return a.shuffleMix(b, 201);
    case 202:
      return a.shuffleMix(b, 202);
    case 203:
      return a.shuffleMix(b, 203);
    case 204:
      return a.shuffleMix(b, 204);
    case 205:
      return a.shuffleMix(b, 205);
    case 206:
      return a.shuffleMix(b, 206);
    case 207:
      return a.shuffleMix(b, 207);
    case 208:
      return a.shuffleMix(b, 208);
    case 209:
      return a.shuffleMix(b, 209);
    case 210:
      return a.shuffleMix(b, 210);
    case 211:
      return a.shuffleMix(b, 211);
    case 212:
      return a.shuffleMix(b, 212);
    case 213:
      return a.shuffleMix(b, 213);
    case 214:
      return a.shuffleMix(b, 214);
    case 215:
      return a.shuffleMix(b, 215);
    case 216:
      return a.shuffleMix(b, 216);
    case 217:
      return a.shuffleMix(b, 217);
    case 218:
      return a.shuffleMix(b, 218);
    case 219:
      return a.shuffleMix(b, 219);
    case 220:
      return a.shuffleMix(b, 220);
    case 221:
      return a.shuffleMix(b, 221);
    case 222:
      return a.shuffleMix(b, 222);
    case 223:
      return a.shuffleMix(b, 223);
    case 224:
      return a.shuffleMix(b, 224);
    case 225:
      return a.shuffleMix(b, 225);
    case 226:
      return a.shuffleMix(b, 226);
    case 227:
      return a.shuffleMix(b, 227);
    case 228:
      return a.shuffleMix(b, 228);
    case 229:
      return a.shuffleMix(b, 229);
    case 230:
      return a.shuffleMix(b, 230);
    case 231:
      return a.shuffleMix(b, 231);
    case 232:
      return a.shuffleMix(b, 232);
    case 233:
      return a.shuffleMix(b, 233);
    case 234:
      return a.shuffleMix(b, 234);
    case 235:
      return a.shuffleMix(b, 235);
    case 236:
      return a.shuffleMix(b, 236);
    case 237:
      return a.shuffleMix(b, 237);
    case 238:
      return a.shuffleMix(b, 238);
    case 239:
      return a.shuffleMix(b, 239);
    case 240:
      return a.shuffleMix(b, 240);
    case 241:
      return a.shuffleMix(b, 241);
    case 242:
      return a.shuffleMix(b, 242);
    case 243:
      return a.shuffleMix(b, 243);
    case 244:
      return a.shuffleMix(b, 244);
    case 245:
      return a.shuffleMix(b, 245);
    case 246:
      return a.shuffleMix(b, 246);
    case 247:
      return a.shuffleMix(b, 247);
    case 248:
      return a.shuffleMix(b, 248);
    case 249:
      return a.shuffleMix(b, 249);
    case 250:
      return a.shuffleMix(b, 250);
    case 251:
      return a.shuffleMix(b, 251);
    case 252:
      return a.shuffleMix(b, 252);
    case 253:
      return a.shuffleMix(b, 253);
    case 254:
      return a.shuffleMix(b, 254);
    case 255:
      return a.shuffleMix(b, 255);
  }
  throw ArgumentError(m);
}

@pragma('vm:never-inline')
Int32x4 i32Mix(Int32x4 a, Int32x4 b, int m) {
  switch (m) {
    case 0:
      return a.shuffleMix(b, 0);
    case 1:
      return a.shuffleMix(b, 1);
    case 2:
      return a.shuffleMix(b, 2);
    case 3:
      return a.shuffleMix(b, 3);
    case 4:
      return a.shuffleMix(b, 4);
    case 5:
      return a.shuffleMix(b, 5);
    case 6:
      return a.shuffleMix(b, 6);
    case 7:
      return a.shuffleMix(b, 7);
    case 8:
      return a.shuffleMix(b, 8);
    case 9:
      return a.shuffleMix(b, 9);
    case 10:
      return a.shuffleMix(b, 10);
    case 11:
      return a.shuffleMix(b, 11);
    case 12:
      return a.shuffleMix(b, 12);
    case 13:
      return a.shuffleMix(b, 13);
    case 14:
      return a.shuffleMix(b, 14);
    case 15:
      return a.shuffleMix(b, 15);
    case 16:
      return a.shuffleMix(b, 16);
    case 17:
      return a.shuffleMix(b, 17);
    case 18:
      return a.shuffleMix(b, 18);
    case 19:
      return a.shuffleMix(b, 19);
    case 20:
      return a.shuffleMix(b, 20);
    case 21:
      return a.shuffleMix(b, 21);
    case 22:
      return a.shuffleMix(b, 22);
    case 23:
      return a.shuffleMix(b, 23);
    case 24:
      return a.shuffleMix(b, 24);
    case 25:
      return a.shuffleMix(b, 25);
    case 26:
      return a.shuffleMix(b, 26);
    case 27:
      return a.shuffleMix(b, 27);
    case 28:
      return a.shuffleMix(b, 28);
    case 29:
      return a.shuffleMix(b, 29);
    case 30:
      return a.shuffleMix(b, 30);
    case 31:
      return a.shuffleMix(b, 31);
    case 32:
      return a.shuffleMix(b, 32);
    case 33:
      return a.shuffleMix(b, 33);
    case 34:
      return a.shuffleMix(b, 34);
    case 35:
      return a.shuffleMix(b, 35);
    case 36:
      return a.shuffleMix(b, 36);
    case 37:
      return a.shuffleMix(b, 37);
    case 38:
      return a.shuffleMix(b, 38);
    case 39:
      return a.shuffleMix(b, 39);
    case 40:
      return a.shuffleMix(b, 40);
    case 41:
      return a.shuffleMix(b, 41);
    case 42:
      return a.shuffleMix(b, 42);
    case 43:
      return a.shuffleMix(b, 43);
    case 44:
      return a.shuffleMix(b, 44);
    case 45:
      return a.shuffleMix(b, 45);
    case 46:
      return a.shuffleMix(b, 46);
    case 47:
      return a.shuffleMix(b, 47);
    case 48:
      return a.shuffleMix(b, 48);
    case 49:
      return a.shuffleMix(b, 49);
    case 50:
      return a.shuffleMix(b, 50);
    case 51:
      return a.shuffleMix(b, 51);
    case 52:
      return a.shuffleMix(b, 52);
    case 53:
      return a.shuffleMix(b, 53);
    case 54:
      return a.shuffleMix(b, 54);
    case 55:
      return a.shuffleMix(b, 55);
    case 56:
      return a.shuffleMix(b, 56);
    case 57:
      return a.shuffleMix(b, 57);
    case 58:
      return a.shuffleMix(b, 58);
    case 59:
      return a.shuffleMix(b, 59);
    case 60:
      return a.shuffleMix(b, 60);
    case 61:
      return a.shuffleMix(b, 61);
    case 62:
      return a.shuffleMix(b, 62);
    case 63:
      return a.shuffleMix(b, 63);
    case 64:
      return a.shuffleMix(b, 64);
    case 65:
      return a.shuffleMix(b, 65);
    case 66:
      return a.shuffleMix(b, 66);
    case 67:
      return a.shuffleMix(b, 67);
    case 68:
      return a.shuffleMix(b, 68);
    case 69:
      return a.shuffleMix(b, 69);
    case 70:
      return a.shuffleMix(b, 70);
    case 71:
      return a.shuffleMix(b, 71);
    case 72:
      return a.shuffleMix(b, 72);
    case 73:
      return a.shuffleMix(b, 73);
    case 74:
      return a.shuffleMix(b, 74);
    case 75:
      return a.shuffleMix(b, 75);
    case 76:
      return a.shuffleMix(b, 76);
    case 77:
      return a.shuffleMix(b, 77);
    case 78:
      return a.shuffleMix(b, 78);
    case 79:
      return a.shuffleMix(b, 79);
    case 80:
      return a.shuffleMix(b, 80);
    case 81:
      return a.shuffleMix(b, 81);
    case 82:
      return a.shuffleMix(b, 82);
    case 83:
      return a.shuffleMix(b, 83);
    case 84:
      return a.shuffleMix(b, 84);
    case 85:
      return a.shuffleMix(b, 85);
    case 86:
      return a.shuffleMix(b, 86);
    case 87:
      return a.shuffleMix(b, 87);
    case 88:
      return a.shuffleMix(b, 88);
    case 89:
      return a.shuffleMix(b, 89);
    case 90:
      return a.shuffleMix(b, 90);
    case 91:
      return a.shuffleMix(b, 91);
    case 92:
      return a.shuffleMix(b, 92);
    case 93:
      return a.shuffleMix(b, 93);
    case 94:
      return a.shuffleMix(b, 94);
    case 95:
      return a.shuffleMix(b, 95);
    case 96:
      return a.shuffleMix(b, 96);
    case 97:
      return a.shuffleMix(b, 97);
    case 98:
      return a.shuffleMix(b, 98);
    case 99:
      return a.shuffleMix(b, 99);
    case 100:
      return a.shuffleMix(b, 100);
    case 101:
      return a.shuffleMix(b, 101);
    case 102:
      return a.shuffleMix(b, 102);
    case 103:
      return a.shuffleMix(b, 103);
    case 104:
      return a.shuffleMix(b, 104);
    case 105:
      return a.shuffleMix(b, 105);
    case 106:
      return a.shuffleMix(b, 106);
    case 107:
      return a.shuffleMix(b, 107);
    case 108:
      return a.shuffleMix(b, 108);
    case 109:
      return a.shuffleMix(b, 109);
    case 110:
      return a.shuffleMix(b, 110);
    case 111:
      return a.shuffleMix(b, 111);
    case 112:
      return a.shuffleMix(b, 112);
    case 113:
      return a.shuffleMix(b, 113);
    case 114:
      return a.shuffleMix(b, 114);
    case 115:
      return a.shuffleMix(b, 115);
    case 116:
      return a.shuffleMix(b, 116);
    case 117:
      return a.shuffleMix(b, 117);
    case 118:
      return a.shuffleMix(b, 118);
    case 119:
      return a.shuffleMix(b, 119);
    case 120:
      return a.shuffleMix(b, 120);
    case 121:
      return a.shuffleMix(b, 121);
    case 122:
      return a.shuffleMix(b, 122);
    case 123:
      return a.shuffleMix(b, 123);
    case 124:
      return a.shuffleMix(b, 124);
    case 125:
      return a.shuffleMix(b, 125);
    case 126:
      return a.shuffleMix(b, 126);
    case 127:
      return a.shuffleMix(b, 127);
    case 128:
      return a.shuffleMix(b, 128);
    case 129:
      return a.shuffleMix(b, 129);
    case 130:
      return a.shuffleMix(b, 130);
    case 131:
      return a.shuffleMix(b, 131);
    case 132:
      return a.shuffleMix(b, 132);
    case 133:
      return a.shuffleMix(b, 133);
    case 134:
      return a.shuffleMix(b, 134);
    case 135:
      return a.shuffleMix(b, 135);
    case 136:
      return a.shuffleMix(b, 136);
    case 137:
      return a.shuffleMix(b, 137);
    case 138:
      return a.shuffleMix(b, 138);
    case 139:
      return a.shuffleMix(b, 139);
    case 140:
      return a.shuffleMix(b, 140);
    case 141:
      return a.shuffleMix(b, 141);
    case 142:
      return a.shuffleMix(b, 142);
    case 143:
      return a.shuffleMix(b, 143);
    case 144:
      return a.shuffleMix(b, 144);
    case 145:
      return a.shuffleMix(b, 145);
    case 146:
      return a.shuffleMix(b, 146);
    case 147:
      return a.shuffleMix(b, 147);
    case 148:
      return a.shuffleMix(b, 148);
    case 149:
      return a.shuffleMix(b, 149);
    case 150:
      return a.shuffleMix(b, 150);
    case 151:
      return a.shuffleMix(b, 151);
    case 152:
      return a.shuffleMix(b, 152);
    case 153:
      return a.shuffleMix(b, 153);
    case 154:
      return a.shuffleMix(b, 154);
    case 155:
      return a.shuffleMix(b, 155);
    case 156:
      return a.shuffleMix(b, 156);
    case 157:
      return a.shuffleMix(b, 157);
    case 158:
      return a.shuffleMix(b, 158);
    case 159:
      return a.shuffleMix(b, 159);
    case 160:
      return a.shuffleMix(b, 160);
    case 161:
      return a.shuffleMix(b, 161);
    case 162:
      return a.shuffleMix(b, 162);
    case 163:
      return a.shuffleMix(b, 163);
    case 164:
      return a.shuffleMix(b, 164);
    case 165:
      return a.shuffleMix(b, 165);
    case 166:
      return a.shuffleMix(b, 166);
    case 167:
      return a.shuffleMix(b, 167);
    case 168:
      return a.shuffleMix(b, 168);
    case 169:
      return a.shuffleMix(b, 169);
    case 170:
      return a.shuffleMix(b, 170);
    case 171:
      return a.shuffleMix(b, 171);
    case 172:
      return a.shuffleMix(b, 172);
    case 173:
      return a.shuffleMix(b, 173);
    case 174:
      return a.shuffleMix(b, 174);
    case 175:
      return a.shuffleMix(b, 175);
    case 176:
      return a.shuffleMix(b, 176);
    case 177:
      return a.shuffleMix(b, 177);
    case 178:
      return a.shuffleMix(b, 178);
    case 179:
      return a.shuffleMix(b, 179);
    case 180:
      return a.shuffleMix(b, 180);
    case 181:
      return a.shuffleMix(b, 181);
    case 182:
      return a.shuffleMix(b, 182);
    case 183:
      return a.shuffleMix(b, 183);
    case 184:
      return a.shuffleMix(b, 184);
    case 185:
      return a.shuffleMix(b, 185);
    case 186:
      return a.shuffleMix(b, 186);
    case 187:
      return a.shuffleMix(b, 187);
    case 188:
      return a.shuffleMix(b, 188);
    case 189:
      return a.shuffleMix(b, 189);
    case 190:
      return a.shuffleMix(b, 190);
    case 191:
      return a.shuffleMix(b, 191);
    case 192:
      return a.shuffleMix(b, 192);
    case 193:
      return a.shuffleMix(b, 193);
    case 194:
      return a.shuffleMix(b, 194);
    case 195:
      return a.shuffleMix(b, 195);
    case 196:
      return a.shuffleMix(b, 196);
    case 197:
      return a.shuffleMix(b, 197);
    case 198:
      return a.shuffleMix(b, 198);
    case 199:
      return a.shuffleMix(b, 199);
    case 200:
      return a.shuffleMix(b, 200);
    case 201:
      return a.shuffleMix(b, 201);
    case 202:
      return a.shuffleMix(b, 202);
    case 203:
      return a.shuffleMix(b, 203);
    case 204:
      return a.shuffleMix(b, 204);
    case 205:
      return a.shuffleMix(b, 205);
    case 206:
      return a.shuffleMix(b, 206);
    case 207:
      return a.shuffleMix(b, 207);
    case 208:
      return a.shuffleMix(b, 208);
    case 209:
      return a.shuffleMix(b, 209);
    case 210:
      return a.shuffleMix(b, 210);
    case 211:
      return a.shuffleMix(b, 211);
    case 212:
      return a.shuffleMix(b, 212);
    case 213:
      return a.shuffleMix(b, 213);
    case 214:
      return a.shuffleMix(b, 214);
    case 215:
      return a.shuffleMix(b, 215);
    case 216:
      return a.shuffleMix(b, 216);
    case 217:
      return a.shuffleMix(b, 217);
    case 218:
      return a.shuffleMix(b, 218);
    case 219:
      return a.shuffleMix(b, 219);
    case 220:
      return a.shuffleMix(b, 220);
    case 221:
      return a.shuffleMix(b, 221);
    case 222:
      return a.shuffleMix(b, 222);
    case 223:
      return a.shuffleMix(b, 223);
    case 224:
      return a.shuffleMix(b, 224);
    case 225:
      return a.shuffleMix(b, 225);
    case 226:
      return a.shuffleMix(b, 226);
    case 227:
      return a.shuffleMix(b, 227);
    case 228:
      return a.shuffleMix(b, 228);
    case 229:
      return a.shuffleMix(b, 229);
    case 230:
      return a.shuffleMix(b, 230);
    case 231:
      return a.shuffleMix(b, 231);
    case 232:
      return a.shuffleMix(b, 232);
    case 233:
      return a.shuffleMix(b, 233);
    case 234:
      return a.shuffleMix(b, 234);
    case 235:
      return a.shuffleMix(b, 235);
    case 236:
      return a.shuffleMix(b, 236);
    case 237:
      return a.shuffleMix(b, 237);
    case 238:
      return a.shuffleMix(b, 238);
    case 239:
      return a.shuffleMix(b, 239);
    case 240:
      return a.shuffleMix(b, 240);
    case 241:
      return a.shuffleMix(b, 241);
    case 242:
      return a.shuffleMix(b, 242);
    case 243:
      return a.shuffleMix(b, 243);
    case 244:
      return a.shuffleMix(b, 244);
    case 245:
      return a.shuffleMix(b, 245);
    case 246:
      return a.shuffleMix(b, 246);
    case 247:
      return a.shuffleMix(b, 247);
    case 248:
      return a.shuffleMix(b, 248);
    case 249:
      return a.shuffleMix(b, 249);
    case 250:
      return a.shuffleMix(b, 250);
    case 251:
      return a.shuffleMix(b, 251);
    case 252:
      return a.shuffleMix(b, 252);
    case 253:
      return a.shuffleMix(b, 253);
    case 254:
      return a.shuffleMix(b, 254);
    case 255:
      return a.shuffleMix(b, 255);
  }
  throw ArgumentError(m);
}

final _bits = Uint32List(4);
final _f32 = Float32List.view(_bits.buffer);

List<int> bitsOfF(Float32x4 v) {
  _f32[0] = v.x;
  _f32[1] = v.y;
  _f32[2] = v.z;
  _f32[3] = v.w;
  return List.of(_bits);
}

List<int> bitsOfI(Int32x4 v) => [v.x, v.y, v.z, v.w].map((x) => x & 0xffffffff).toList();

void main() {
  // Distinct bit patterns per lane, including -0.0 and a negative value.
  final a = Float32x4(1.5, -0.0, 3.25, -7.0), b = Float32x4(10.5, 20.0, -30.75, 40.125);
  final ia = Int32x4(0x11111111, -2, 0x33333333, 0x44444444);
  final ib = Int32x4(0x55555555, 0x66666666, -0x77777777, 0x7fffffff);
  final la = bitsOfF(a), lb = bitsOfF(b), lia = bitsOfI(ia), lib = bitsOfI(ib);
  for (var m = 0; m < 256; m++) {
    final l = [m & 3, (m >> 2) & 3, (m >> 4) & 3, (m >> 6) & 3];
    Expect.listEquals([for (final i in l) la[i]], bitsOfF(f32Shuffle(a, m)), 'Float32x4.shuffle $m');
    Expect.listEquals([for (final i in l) lia[i]], bitsOfI(i32Shuffle(ia, m)), 'Int32x4.shuffle $m');
    Expect.listEquals([la[l[0]], la[l[1]], lb[l[2]], lb[l[3]]], bitsOfF(f32Mix(a, b, m)), 'Float32x4.shuffleMix $m');
    Expect.listEquals([lia[l[0]], lia[l[1]], lib[l[2]], lib[l[3]]], bitsOfI(i32Mix(ia, ib, m)),
        'Int32x4.shuffleMix $m');
  }
}
