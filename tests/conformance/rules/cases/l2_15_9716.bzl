//! case: l2_15_9716
//! doc: stdlib
//! section: 2.15
//! title: a span local bound by name to input is accepted by the BinaryDeserializer constructor
//! rule: public constructor(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false);
//! cites: 2.15, 4.15
//! expect: accept
//! notes: Harvested from the #9804 review (r43-rev-c235-9804, probe p4, named-argument half). Accepting
//!   twin of l2_15_9713: the named input argument is a span local, not the array. Compile-only; it
//!   does not observe #9800.
module Conf;

import System.Serialization;

public class Program
  public static method Open(): int
    var a := new Array<byte>(8);
    var s := a.AsReadOnlySpan();
    using var d := new BinaryDeserializer(input := s);
    using var e := new BinaryDeserializer(ignoreUnknownFields := true, input := s);
    return 0;
  end Open;
end Program;
