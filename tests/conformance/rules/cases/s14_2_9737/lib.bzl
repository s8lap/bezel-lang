module Lib;
public class SBase: ISerializer
  public Log: string := "";
  public method WriteInt(value: long) end WriteInt;
  public method WriteUInt(value: ulong) end WriteUInt;
  public method WriteFloat(value: double) end WriteFloat;
  public method WriteDecimal(value: decimal) end WriteDecimal;
  public method WriteBool(value: bool) end WriteBool;
  public method WriteString(value: string) Log := Log + "str:" + value + ";"; end WriteString;
  public method WriteChar(value: char) end WriteChar;
  public method WriteNull() end WriteNull;
  public method BeginObject(fieldCount: int) end BeginObject;
  public method WriteFieldName(name: string) end WriteFieldName;
  public method EndObject() end EndObject;
  public method BeginArray(elementCount: int) end BeginArray;
  public method EndArray() end EndArray;
end SBase;
