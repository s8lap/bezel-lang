//! case: s2_8_2_7166
//! doc: spec
//! section: 2.8.2
//! title: a method reference formed in an IMPORTED generic body takes the instantiation's signature
//! rule: A reference's formed type (§12.7 Function-typed targets) is the callee's own
//!   signature read as a function type
//!   ... An external instantiation behaves identically to a same-module instantiation
//!   of the same generic at the same arguments
//!   ... Method references work for static methods, instance methods (the instance is captured
//!   at formation — by reference for class- or interface-typed receivers, by copy for
//!   value-shaped receivers — a record, an enum, a copyable choice, a non-owning inline
//!   array, a primitive, the unit value, and the two identity-free reference values,
//!   `string` and a function value … ), properties, and extension methods.
//! cites: 27.6, 2.8.2, 14.1
//! expect: run
//! stdout: X Y
//! issue: 10910
//! notes: Harvested from the #3524/#10910 review's corpus-candidates
//!   (zF_meth). The generic class is another module's, so its body is the
//!   importer's to run at the instantiation: §2.8.2 says an external
//!   instantiation behaves identically to a same-module instantiation of the
//!   same generic at the same arguments, and §27.6's rule says the reference
//!   is formed over the instance method, with the receiver captured at
//!   formation. The two instantiations the importer names each read their
//!   own signature, so the uppercased string each carries is its own.
module Conf;
import System;
import Lib;

public class Program
  public static method Main(): int
    using var a := new G<long>();
    using var b := new G<string>();
    Console.WriteLine($"{a.R("x")} {b.R("y")}");
    return 0;
  end Main;
end Program;
