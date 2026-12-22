//! case: s9_8_0054
//! doc: spec
//! section: 9.8
//! title: a nested collection is admitted in an owning collection component
//! rule: The collection's slots own or copy what the reader produces. A class-typed element, a nested collection included, needs the owning family
//! cites: 9.8, 28.11
//! expect: accept
//! issue: 8510
module Conf;

public class Doc: ISerializable, IDeserializable
  public owned Tags: OwningArray<Array<int>>;

  public constructor(owned tags: OwningArray<Array<int>>)
    Tags := tags;
  end constructor;
end Doc;
