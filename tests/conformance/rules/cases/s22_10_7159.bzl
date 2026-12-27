//! case: s22_10_7159
//! doc: spec
//! section: 22.10
//! title: a method body may not use a plain function-typed primary-constructor parameter
//! rule: A reference in a body position captures it into a compiler-generated field, which is a
//!   store of a call-bounded parameter in a field, so that reference is a compile error whatever
//!   the caller passes
//! cites: 22.10, 40.1
//! expect: reject
//! diagnostic: work
module Conf;

public class Later(work: () -> int)
  public method Go(): int => work();
end Later;

public class Program
  public static method Main()
    using var later := new Later(lambda() => 1);
    Console.WriteLine(later.Go());
  end Main;
end Program;
