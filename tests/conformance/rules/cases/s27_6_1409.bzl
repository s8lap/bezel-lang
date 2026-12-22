//! case: s27_6_1409
//! doc: spec
//! section: 27.6
//! title: a reference to a static method with an out parameter writes the caller's location
//! rule: Modifier slots are part of the signature, so a member with a `ref` or `out` parameter is formed like any other
//! cites: 27.6, 27.1, 22.3
//! expect: run
//! stdout: 4
//! issue: 10688
module Conf;

public class Program
  static method Half(n: int, out r: int): bool
    r := n / 2;
    return true;
  end Half;

  public static method Main()
    var h: (int, out int) -> bool := Half;
    if h(8, out var q) then Console.WriteLine(q); end if;
  end Main;
end Program;
