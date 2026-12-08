//! case: s14_2_5804
//! doc: spec
//! section: 14.2
//! title: a class deriving from IOException satisfies a method bound where T: IFailure
//! rule: that lists I (or any interface extending I) in its inheritance clause, that
//!   inherits from a class which conforms to I
//! cites: 14.2, 31.4
//! expect: run
//! output: 1
//! notes: FileNotFoundException derives from IOException (stdlib 7.5: all derive from
//!   IOException), which conforms to IFailure by listing it, so the derived
//!   class conforms by inheritance (rule 1, a class that inherits from a
//!   class which conforms to I).
module Conf;
import System.IO;
public class Helpers
  public static method Tag<T>(): int where T: IFailure
    return 1;
  end Tag;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Tag<FileNotFoundException>());
    return 0;
  end Main;
end Program;
