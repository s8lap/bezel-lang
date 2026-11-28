//! case: l2_15_9711
//! doc: stdlib
//! section: 2.15
//! title: a bare Array<byte> is not accepted by the BinaryDeserializer constructor
//! rule: public constructor(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false);
//! cites: 2.15, spec 5.1, 4.15
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from the #9804 review (r43-rev-c235-9804; the issue's own shape, replacing probe p5
//!   whose Array<int> had a second ground). BinaryDeserializer's constructors take a
//!   ReadOnlySpan<byte> or a ReadOnlyArraySpan<byte> (here) and nothing else; spec 5.1's
//!   implicit-conversion table has no Array<T> -> span row, so the argument matches no constructor.
//!   Twin: l2_15_9712 (AsReadOnlySpan()). Green on staging (fix #9804).
module Conf;

import System.Serialization;

public class Program
  public static method Main(): int
    var a := new Array<byte>(8);
    using var d := new BinaryDeserializer(a);
    return 0;
  end Main;
end Program;
