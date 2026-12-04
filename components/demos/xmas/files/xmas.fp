# xmas.fp -- XmasPanel in the AMIX subpanel of the front panel (demos/xmas).
# In /etc/dt/appconfig-hw/z3660-core1/types/C: CDE reads it only when
# amix-hw finds the Z3660 (Xsession.d/0013.amix-hw), so the control shows
# only on a machine with the board.

CONTROL XmasPanel
{
	TYPE		icon
	CONTAINER_NAME	AmixPanel
	CONTAINER_TYPE	SUBPANEL
	POSITION_HINTS	14
	ICON		Xmas
	LABEL		Christmas Demo
	PUSH_ACTION	Xmas
	HELP_STRING	The AMIX Christmas demo, drawn by the Z3660's ARM core 1, music on HDMI (demos/xmas): Esc or a click quits
}
