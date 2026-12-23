//! case: s35_12_9991
//! doc: spec
//! section: 35.12
//! title: a generic choice instantiated at Type is sendable
//! rule: iff it is value-like and every payload field's type is sendable
//! cites: 30.14, 35.4
//! expect: run
//! stdout: 7
//! issue: 11151
//! notes: rv-minimax-B corpus-candidates/t06_opt_at_Type
module Conf;
import System;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public choice Opt<T>
  Some(V: T), None;
end Opt;

public class Program
  public static method Main(): int
    Console.WriteLine(Chk<Opt<Type>>.Ok());
    return 0;
  end Main;
end Program;
