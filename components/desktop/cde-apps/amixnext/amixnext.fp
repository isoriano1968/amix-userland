# amixnext.fp -- AmixNeXTPanel in the AMIX subpanel of the front panel (desktop/cde-amixnext).
# In /etc/dt/appconfig-hw/z3660-core1/types/C: CDE reads it only when
# amix-hw finds the Z3660 (Xsession.d/0013.amix-hw), so the control shows
# only on a machine with the board.

CONTROL AmixNeXTPanel
{
	TYPE		icon
	CONTAINER_NAME	AmixPanel
	CONTAINER_TYPE	SUBPANEL
	POSITION_HINTS	14
	ICON		AmixNeXT
	LABEL		NeXT
	PUSH_ACTION	AmixNeXT
	DROP_ACTION	AmixNeXT
	HELP_STRING	A NeXTcube or NeXTstation on the Z3660's ARM core 1 (emulators/c1next): drop a .dd disk image here to boot it
}
