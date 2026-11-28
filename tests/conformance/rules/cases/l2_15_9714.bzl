//! case: l2_15_9714
//! doc: stdlib
//! section: 2.15
//! title: a bare Array<byte> is not accepted by the JsonDeserializer constructor taking options
//! rule: public constructor(input: ReadOnlyArraySpan<byte>, options: JsonOptions);
//! cites: 2.15, spec 5.1
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from the #9804 review (r43-rev-c235-9804, probe p7). JsonDeserializer's options parity
//!   constructors take ReadOnlySpan<byte>, ReadOnlyArraySpan<byte> or string; none takes Array<byte>.
//!   JsonOptions is built with all five components (stdlib 2.15: a positional record admits no
//!   defaults).
module Conf;

import System.Serialization;

public class Program
  public static method Main(): int
    var a := new Array<byte>(8);
    using var d := new JsonDeserializer(a, new JsonOptions(false, 2, false, false, 64));
    return 0;
  end Main;
end Program;
