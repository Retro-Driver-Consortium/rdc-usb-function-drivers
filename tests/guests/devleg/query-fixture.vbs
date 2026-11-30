'
' Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
'
' Inventory provider for the generated NT device query's host self-test.
Class FixtureNode
    Public DeviceID, Name, ConfigManagerErrorCode, Properties_
End Class

Class FixtureValue
    Public Value
End Class

Function fixture_node(instance, driver)
    Dim node, prop
    Set node = New FixtureNode
    node.DeviceID = "USB\VID_0525&PID_A4A2\" & instance
    node.Name = "Device (RDC)"
    node.ConfigManagerErrorCode = 0
    Set node.Properties_ = CreateObject("Scripting.Dictionary")
    Set prop = New FixtureValue
    prop.Value = driver
    node.Properties_.Add "Service", prop
    Set fixture_node = node
End Function

Function fixture_inventory(mode)
    Dim first, second
    Set first = fixture_node("FIRST", "usb_rndisx")
    Set second = fixture_node("SECOND", "usb_rndisx")
    Select Case mode
        Case "all", "missing", "stopped"
            fixture_inventory = Array(first, second)
        Case "wrong-service"
            Set second = fixture_node("SECOND", "USBSTOR")
            fixture_inventory = Array(first, second)
        Case Else
            fixture_inventory = Array()
    End Select
End Function
