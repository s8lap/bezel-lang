//! case: s26_5_9907
//! doc: spec
//! section: 26.5
//! title: a user class named TextReader keeps its own member surface
//! rule: If `x`'s declared type (or any base type) *declares* any instance member named `Foo`
//! cites: 26.5, 2.3
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, a_userclass). The unknown-member diagnostic for the
//!   stdlib's declaration-less I/O types must not fire for a user declaration of the same name: Mine is
//!   declared on this class, so instance resolution finds it. Trace: Mine returns 4.
module Conf;

public class TextReader
  public method Mine(): int
    return 4;
  end Mine;
end TextReader;

public class Program
  public static method Main()
    var t := new TextReader();
    Console.WriteLine(t.Mine());
  end Main;
end Program;
