//! case: s30_14_9990
//! doc: spec
//! section: 30.14
//! title: a plain class field reached through a second path of an ownership cycle refuses
//! rule: and no non-owned class-typed fields other than Type-typed ones
//! cites: 30.14
//! expect: reject
//! diagnostic: does not satisfy the constraint `where T: sendable`
//! notes: Trace: N3.K is a non-owned class field; N3 is reachable from Root, so Root is not transfer-closed.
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
public sealed class N1
  private owned _b: N2? := null;
end N1;
public sealed class N2
  private owned _a: N1? := null;
  private owned _c: N3? := null;
end N2;
public sealed class N3
  private owned _b: N2? := null;
  private owned _a: N1? := null;
  public property K: Klass? := null;
end N3;
public sealed class Root
  private owned _x: N1? := null;
  private owned _y: N1? := null;
  private owned _z: N2? := null;
end Root;
public class Program
  public static method Main(): int
    Console.WriteLine(S<Root>.Ok());
    return 0;
  end Main;
end Program;
