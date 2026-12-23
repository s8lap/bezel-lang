//! case: s37_8_0002
//! doc: spec
//! section: 37.8
//! title: a string a TryPeek out var received stays readable after the stack is disposed
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any
//!   live location refers to it
//! cites: 22.4
//! expect: run
//! stdout: key7
//! notes: rv-11050 corpus-candidates/peek_recipient_survives_dispose
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var s := new Stack<string>(); s.Push($"key{7}"); if s.TryPeek(out var r) then s.Dispose(); var y := $"zzz{8}"; Console.WriteLine(r); end;
    return 0;
  end Main;
end Program;
