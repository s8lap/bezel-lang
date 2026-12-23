//! case: s37_8_0001
//! doc: spec
//! section: 37.8
//! title: a string a TryGetValue out var received stays readable after the key is removed
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any
//!   live location refers to it
//! cites: 22.4
//! expect: run
//! stdout: key7
//! notes: rv-11050 corpus-candidates/dict_recipient_survives_remove
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    using var d := new Dictionary<string, string>(); d["a"] := $"key{7}"; if d.TryGetValue("a", out var r) then d.Remove("a"); var y := $"zzz{8}"; Console.WriteLine(r); end;
    return 0;
  end Main;
end Program;
