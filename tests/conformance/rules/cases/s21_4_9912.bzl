//! case: s21_4_9912
//! doc: spec
//! section: 21.4
//! title: a nullable annotation over nullable elements is admitted
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! stdout: 2
module Conf;
// trace: Array<int?> yields int?; the identity conversion applies (§5.1), and two elements give two
// trace: iterations

public class Program
  public static method Main()
    var a := new Array<int?>();
    a.Add(1);
    a.Add(null);
    var n := 0;
    for var x: int? in a do
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
