//! case: s30_14_9986
//! doc: spec
//! section: 30.14
//! title: eighty instantiations of one sealed class under one root are sendable
//! rule: Mutually-recursive owned references among sendable classes are admitted;
//!   the property is evaluated coinductively (assume the types under test
//!   sendable, then check the rules).
//! cites: 30.14
//! expect: run
//! output: 7
//! notes: Trace: each P<[n]int> holds an inline array of int, a sendable value.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class Klass
  public property N: int := 0;
end Klass;
public sealed class P<T>
  public property V: T? := null;
end P;
public sealed class Root
  private owned _f1: P<[1]int>? := null;
  private owned _f2: P<[2]int>? := null;
  private owned _f3: P<[3]int>? := null;
  private owned _f4: P<[4]int>? := null;
  private owned _f5: P<[5]int>? := null;
  private owned _f6: P<[6]int>? := null;
  private owned _f7: P<[7]int>? := null;
  private owned _f8: P<[8]int>? := null;
  private owned _f9: P<[9]int>? := null;
  private owned _f10: P<[10]int>? := null;
  private owned _f11: P<[11]int>? := null;
  private owned _f12: P<[12]int>? := null;
  private owned _f13: P<[13]int>? := null;
  private owned _f14: P<[14]int>? := null;
  private owned _f15: P<[15]int>? := null;
  private owned _f16: P<[16]int>? := null;
  private owned _f17: P<[17]int>? := null;
  private owned _f18: P<[18]int>? := null;
  private owned _f19: P<[19]int>? := null;
  private owned _f20: P<[20]int>? := null;
  private owned _f21: P<[21]int>? := null;
  private owned _f22: P<[22]int>? := null;
  private owned _f23: P<[23]int>? := null;
  private owned _f24: P<[24]int>? := null;
  private owned _f25: P<[25]int>? := null;
  private owned _f26: P<[26]int>? := null;
  private owned _f27: P<[27]int>? := null;
  private owned _f28: P<[28]int>? := null;
  private owned _f29: P<[29]int>? := null;
  private owned _f30: P<[30]int>? := null;
  private owned _f31: P<[31]int>? := null;
  private owned _f32: P<[32]int>? := null;
  private owned _f33: P<[33]int>? := null;
  private owned _f34: P<[34]int>? := null;
  private owned _f35: P<[35]int>? := null;
  private owned _f36: P<[36]int>? := null;
  private owned _f37: P<[37]int>? := null;
  private owned _f38: P<[38]int>? := null;
  private owned _f39: P<[39]int>? := null;
  private owned _f40: P<[40]int>? := null;
  private owned _f41: P<[41]int>? := null;
  private owned _f42: P<[42]int>? := null;
  private owned _f43: P<[43]int>? := null;
  private owned _f44: P<[44]int>? := null;
  private owned _f45: P<[45]int>? := null;
  private owned _f46: P<[46]int>? := null;
  private owned _f47: P<[47]int>? := null;
  private owned _f48: P<[48]int>? := null;
  private owned _f49: P<[49]int>? := null;
  private owned _f50: P<[50]int>? := null;
  private owned _f51: P<[51]int>? := null;
  private owned _f52: P<[52]int>? := null;
  private owned _f53: P<[53]int>? := null;
  private owned _f54: P<[54]int>? := null;
  private owned _f55: P<[55]int>? := null;
  private owned _f56: P<[56]int>? := null;
  private owned _f57: P<[57]int>? := null;
  private owned _f58: P<[58]int>? := null;
  private owned _f59: P<[59]int>? := null;
  private owned _f60: P<[60]int>? := null;
  private owned _f61: P<[61]int>? := null;
  private owned _f62: P<[62]int>? := null;
  private owned _f63: P<[63]int>? := null;
  private owned _f64: P<[64]int>? := null;
  private owned _f65: P<[65]int>? := null;
  private owned _f66: P<[66]int>? := null;
  private owned _f67: P<[67]int>? := null;
  private owned _f68: P<[68]int>? := null;
  private owned _f69: P<[69]int>? := null;
  private owned _f70: P<[70]int>? := null;
  private owned _f71: P<[71]int>? := null;
  private owned _f72: P<[72]int>? := null;
  private owned _f73: P<[73]int>? := null;
  private owned _f74: P<[74]int>? := null;
  private owned _f75: P<[75]int>? := null;
  private owned _f76: P<[76]int>? := null;
  private owned _f77: P<[77]int>? := null;
  private owned _f78: P<[78]int>? := null;
  private owned _f79: P<[79]int>? := null;
  private owned _f80: P<[80]int>? := null;
end Root;
public class Program
  public static method Main(): int
    Console.WriteLine(S<Root>.Ok());
    return 0;
  end Main;
end Program;
