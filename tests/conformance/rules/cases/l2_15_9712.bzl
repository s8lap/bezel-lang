//! case: l2_15_9712
//! doc: stdlib
//! section: 2.15
//! title: the span view of an Array<byte> is accepted by the BinaryDeserializer constructor
//! rule: public constructor(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false);
//! cites: 2.15, 4.15
//! expect: accept
//! notes: Harvested from the #9804 review (r43-rev-c235-9804, probes p2 and p4). Accepting twin of
//!   l2_15_9711: the only edit is Array<byte> -> a.AsReadOnlySpan(). Compile-only: it does not
//!   observe the separate #9800 leak of this spelling.
module Conf;

import System.Serialization;

public class Program
  public static method Open(): int
    var a := new Array<byte>(8);
    using var d := new BinaryDeserializer(a.AsReadOnlySpan());
    using var e := new BinaryDeserializer(a.AsReadOnlySpan(), true);
    return 0;
  end Open;
end Program;
