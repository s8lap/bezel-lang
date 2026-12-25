//! case: s9_8_7058
//! doc: spec
//! section: 9.8
//! title: a record with no explicit constructor is constructed at the storage level
//! rule: A record that declares no explicit constructor is constructed directly from
//!   the read components at the storage level
//! cites: 9.8
//! expect: run
//! output: 1 5
//! notes: Harvested from the #8080 review's corpus-candidates
//!   (e02_explicit_field_no_ctor). The record declares no explicit constructor,
//!   so the synthesized `Deserialize` constructs it directly from the read
//!   components; the explicit field is not a component, so it is not read.
module Conf;
import System.Serialization;
public record R: ISerializable, IDeserializable
  public readonly property Lo: int;
  public readonly property Hi: int;
  private equality skip _span: int;
end R;
public class Program
  public static method Main()
    using var d := new JsonDeserializer("{\"Lo\": 1, \"Hi\": 5}");
    var back := R.Deserialize(d);
    Console.WriteLine($"{back.Lo} {back.Hi}");
  end Main;
end Program;
