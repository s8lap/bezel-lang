//! case: l2_15_9713
//! doc: stdlib
//! section: 2.15
//! title: a bare Array<byte> bound by name to input is not accepted by the BinaryDeserializer constructor
//! rule: public constructor(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false);
//! cites: 2.15, spec 5.1, 22.5
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from the #9804 review (r43-rev-c235-9804, probe p6). The named-argument spelling
//!   (ignoreUnknownFields first, input := a second) binds the same parameter as l2_15_9711, so the
//!   argument type is still Array<byte> against a span parameter.
module Conf;

import System.Serialization;

public class Program
  public static method Main(): int
    var a := new Array<byte>(8);
    using var d := new BinaryDeserializer(ignoreUnknownFields := true, input := a);
    return 0;
  end Main;
end Program;
