//! case: s9_8_0057
//! doc: spec
//! section: 9.8
//! title: a borrowing collection field is not a serialized component
//! rule: The component is an `owned` field
//! cites: 9.8
//! expect: reject
//! diagnostic: Tags
//! issue: 8510
module Conf;

public class Doc: ISerializable, IDeserializable
  public Tags: Array<string>;

  public constructor(tags: Array<string>)
    Tags := tags;
  end constructor;
end Doc;
