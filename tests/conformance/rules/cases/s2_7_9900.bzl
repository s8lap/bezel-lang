//! case: s2_7_9900
//! doc: spec
//! section: 2.7
//! title: a lambda naming this inside a static method of a record is rejected
//! rule: a static body has no `this`
//! cites: 2.7, 9.4, 27.3
//! expect: reject
//! diagnostic: this
//! notes: Harvested from the #9560 review (r43-rev-m246-9560, p8_static_invalid). A static member has no
//!   `this`, so a lambda in it that names `this` has nothing to capture. Accepting twin: s9_4_9930, the same
//!   lambda in an instance method.
module Conf;

public record N(Age: int)
  public static method S(): () -> N => lambda() => this;
end N;

public class Program
  public static method Main()
    Console.WriteLine(1);
  end Main;
end Program;
