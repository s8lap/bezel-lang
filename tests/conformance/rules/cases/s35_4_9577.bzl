//! case: s35_4_9577
//! doc: spec
//! section: 35.4
//! title: a choice with a Type payload may be a class field
//! rule: Payloads whose declared types are runtime-managed reference types (`string`,
//!   `Type`, function types) are classification-neutral — and neutral for
//!   holds-borrows
//! cites: 9.7, 15.3
//! expect: run
//! stdout: ok
//! issue: 11151
//! notes: rv-minimax-B corpus-candidates/t35_field_ok_Type
module Conf;
import System;
public class Res
  public X: int := 5;
end Res;
public choice Ch
  A(V: Type), B;
end Ch;
public class H
  public F: Ch? := null;
end H;

public class Program
  public static method Main(): int
    using var h := new H();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
