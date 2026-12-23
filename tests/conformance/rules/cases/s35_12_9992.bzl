//! case: s35_12_9992
//! doc: spec
//! section: 35.12
//! title: a choice instantiated at a class payload beside a Type payload is not sendable
//! rule: iff it is value-like and every payload field's type is sendable
//! cites: 30.14, 35.4
//! expect: reject
//! diagnostic: sendable
//! notes: rv-minimax-B corpus-candidates/t05_generic_mixed_res
module Conf;
import System;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Res
  public X: int := 5;
end Res;
public choice Ch<T>
  A(V: Type), B(W: T);
end Ch;

public class Program
  public static method Main(): int
    Console.WriteLine(Chk<Ch<Res>>.Ok());
    return 0;
  end Main;
end Program;
